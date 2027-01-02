#include "core/engine.h"

#include "core/saver.h"
#include "core/tunnelmask.h"
#include "core/matchping.h"
#include "core/linebw.h"
#include "core/light.h"
#include "core/sensors.h"
#include "util.h"
#include <windows.h>
#include <mmsystem.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <shlobj.h>
#include "windivert.h"

// Start tracing: see the declaration in engine.h.
void (*g_engineStartTrace)(const char*) = nullptr;
namespace {
void st(const char* what) {
  if (g_engineStartTrace) g_engineStartTrace(what);
}
}  // namespace


static const char* kPlainFilter = "!loopback and (tcp or udp)";

// A receive that keeps failing means the handle is gone, not that the line is
// quiet: no timeout is set, so a good handle blocks instead of returning. A
// hundred tries at 1 ms apart is a moment of grace, then the loop hands the
// handle back to the control loop to rebuild.
static constexpr int kRecvFailsBeforeRebuild = 100;

// Things that draw frames but are not games. Everything else that presents at a
// real frame rate and owns the screen is treated as a game, which is how
// detection generalises instead of growing a list of titles.
bool IsDesktopDrawer(const std::string& n) {
  static const char* kNo[] = {
      "flowlock.exe", "explorer.exe", "dwm.exe", "searchhost.exe", "startmenuexperiencehost.exe",
      "shellexperiencehost.exe", "textinputhost.exe", "chrome.exe", "msedge.exe", "firefox.exe",
      "brave.exe", "opera.exe", "vivaldi.exe", "discord.exe", "spotify.exe", "vlc.exe", "mpc-hc64.exe",
      "wmplayer.exe", "obs64.exe", "obs32.exe", "teams.exe", "ms-teams.exe", "zoom.exe", "code.exe",
      "devenv.exe", "photoshop.exe", "premiere pro.exe", "netflix.exe", "spotifywebhelper.exe",
      "systemsettings.exe", "applicationframehost.exe", "lockapp.exe", "taskmgr.exe",
      "resolve.exe", "blender.exe", "sldworks.exe", "mstsc.exe", "riotclientservices.exe", "riotclientux.exe",
      "epicgameslauncher.exe", "battle.net.exe", "steamwebhelper.exe", "unrealeditor.exe", "unity.exe", "vmware.exe", "vmware-vmx.exe",
      // The user's own programs: an Electron app draws its whole interface
      // through the GPU and, maximised, covers the screen - which is a game by
      // the shape test and nothing like a game in fact.
      "poof.exe", "vyron.exe", "vision.exe", "vyron-app.exe",
  };
  for (const char* x : kNo)
    if (n == x) return true;
  // An installer or an updater draws a window and animates a progress bar; it is
  // never a game and it must never take the screen from one.
  static const char* kSetup[] = {"unins", "setup", "install", "update", "installer", "msiexec.exe", "wuauclt.exe"};
  for (const char* x : kSetup)
    if (n.find(x) != std::string::npos) return true;
  return false;
}
namespace {
// The driver refuses an open for a moment after it has been replaced or its
// service restarted (error 1072, "marked for deletion"), and briefly after a
// hard reset (31). Giving up on the first refusal leaves the machine unshaped
// without telling anyone, so wait a moment and ask again.
HANDLE OpenWithRetry(const char* filter, WINDIVERT_LAYER layer, INT16 prio, UINT64 flags, DWORD& last) {
  HANDLE h = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 12; attempt++) {
    h = WinDivertOpen(filter, layer, prio, flags);
    if (h != INVALID_HANDLE_VALUE) return h;
    last = GetLastError();
    // After a fresh install the driver can still be loading when the device is
    // opened, and opening it then is the known 0xD1 bugcheck path. The three
    // codes that mean "not ready yet" all get a bounded wait: 1072 marked for
    // deletion, 31 a device that is not ready, 1056 the service still starting.
    if (last != 1072 && last != 31 && last != 1056) return h;
    Sleep(last == 1056 ? 500 : 200);
  }
  return h;
}

// WinDivert rejects a parameter it cannot honour and says so in the return
// value. Ignoring that is how the shaping queue sat at the driver's 2000 ms
// default while this code believed it was 40: QUEUE_TIME has a floor of 100 ms,
// so 40 was refused and nothing said so. Every set is checked and read back now,
// and the applied queue time is published so it can never fail silently again.
UINT64 SetParamChecked(HANDLE h, WINDIVERT_PARAM p, UINT64 want) {
  WinDivertSetParam(h, p, want);
  UINT64 got = 0;
  if (!WinDivertGetParam(h, p, &got)) return 0;
  return got;
}

}  // namespace


#ifndef PROCESS_POWER_THROTTLING_EXECUTION_SPEED
#define PROCESS_POWER_THROTTLING_EXECUTION_SPEED 0x1
typedef struct _PROCESS_POWER_THROTTLING_STATE {
  ULONG Version;
  ULONG ControlMask;
  ULONG StateMask;
} PROCESS_POWER_THROTTLING_STATE, *PPROCESS_POWER_THROTTLING_STATE;
#endif

using Clock = std::chrono::steady_clock;

// One line per guard state change, so support and the CI measurement can see
// when the guard acted and what it saw, without reading the interface.
static void LogGuard(const PingGuard& g, double ms, bool enabled, bool forced) {
  PWSTR p = nullptr;
  std::filesystem::path dir = L".";
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) {
    dir = std::filesystem::path(p) / L"FlowLock";
    CoTaskMemFree(p);
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  auto path = dir / L"pingguard.log";
  std::error_code sz;
  auto have = std::filesystem::file_size(path, sz);
  if (!sz && have > 256 * 1024) std::filesystem::remove(path, sz);
  std::ofstream f(path, std::ios::app);
  if (!f) return;
  auto since = std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
                   .count();
  f << since << " state=" << (int)g.state() << " rtt=" << (int)ms << " normal=" << (int)g.normalMs()
    << " loss=" << (int)(g.lossPct() + 0.5) << " jitter=" << (int)(g.jitterMs() + 0.5)
    << " sent=" << g.sent() << " lost=" << g.lost() << " enabled=" << (enabled ? 1 : 0)
    << " forced=" << (forced ? 1 : 0) << "\n";
}

static std::string ExeNameFromPid(uint32_t pid) {
  if (pid == 0) return "idle";
  if (pid == 4) return "system";
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return "unknown";
  wchar_t buf[MAX_PATH * 2];
  DWORD n = (DWORD)(sizeof(buf) / sizeof(buf[0]));
  std::string out = "unknown";
  if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
    std::wstring w(buf, n);
    size_t pos = w.find_last_of(L"\\/");
    if (pos != std::wstring::npos) w = w.substr(pos + 1);
    out = Lower(Narrow(w));
  }
  CloseHandle(h);
  return out;
}

static std::string ExePathFromPid(uint32_t pid) {
  if (pid <= 4) return "";
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return "";
  wchar_t buf[MAX_PATH * 2];
  DWORD n = (DWORD)(sizeof(buf) / sizeof(buf[0]));
  std::string out;
  if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
    // The firewall API rejects 8.3 short-name paths, and Windows hands them out
    // for processes started through a short-named directory (TEMP on CI
    // machines is one). Normalize to the long form when the file still exists.
    wchar_t longBuf[MAX_PATH * 2];
    DWORD ln = GetLongPathNameW(buf, longBuf, (DWORD)(sizeof(longBuf) / sizeof(longBuf[0])));
    if (ln > 0 && ln < (DWORD)(sizeof(longBuf) / sizeof(longBuf[0])))
      out = Narrow(std::wstring(longBuf, ln));
    else
      out = Narrow(std::wstring(buf, n));
  }
  CloseHandle(h);
  return out;
}

// Window-title signals, so a game is recognised even when its exe name changes
// between patches. Matched against the foreground window title, lowercase.
struct GameSig { const char* exe; const char* title; };
static const GameSig kSignals[] = {
    {"valorant-win64-shipping.exe", "valorant"}, {"cs2.exe", "counter-strike"},
    {"dota2.exe", "dota 2"}, {"leagueoflegends.exe", "league of legends"},
    {"r5apex.exe", "apex legends"}, {"fortniteclient-win64-shipping.exe", "fortnite"},
    {"overwatch.exe", "overwatch"}, {"rocketleague.exe", "rocket league"},
    {"deadlock.exe", "deadlock"}, {"marvel-win64-shipping.exe", "marvel rivals"},
    {"cod.exe", "call of duty"}, {"modernwarfare.exe", "call of duty"},
    {"rainbowsix.exe", "rainbow six"}, {"r6-siege.exe", "rainbow six"},
    {"pubg.exe", "pubg"}, {"tslgame.exe", "pubg"}, {"destiny2.exe", "destiny 2"},
    {"rustclient.exe", "rust"}, {"escapefromtarkov.exe", "escape from tarkov"},
    {"genshinimpact.exe", "genshin impact"}, {"thefinals.exe", "the finals"},
    {"bf2042.exe", "battlefield"}, {"bf6.exe", "battlefield"},
    {"deltaforceclient-win64-shipping.exe", "delta force"}, {"gta5.exe", "grand theft auto"},
    {"warframe.x64.exe", "warframe"}, {"minecraft.windows.exe", "minecraft"},
};
static const char* kLaunchers[] = {"riotclientservices.exe", "battle.net.exe", "steam.exe",
                                   "epicgameslauncher.exe", "eadesktop.exe", "ubisoftconnect.exe",
                                   "galaxyclient.exe", "riot client.exe"};

static bool IsLauncherName(const std::string& n) {
  for (const char* l : kLaunchers)
    if (n == l) return true;
  return false;
}

static bool IsSignalExe(const std::string& n) {
  for (const auto& s : kSignals)
    if (n == s.exe) return true;
  return false;
}

Engine::Engine(Config& cfg) : cfg_(cfg) {
  selfPid_ = GetCurrentProcessId();
  policy_ = std::make_shared<Policy>();
}
Engine::~Engine() { stop(); }

// True for addresses that never cross the ISP link: loopback, LAN, link-local,
// multicast. A quota is about what the connection is billed for, so these are
// not counted even though they are real traffic on the machine.
static bool IsLanV4(uint32_t a) {
  if ((a >> 24) == 127 || (a >> 24) == 10 || (a >> 24) == 0) return true;
  if ((a >> 20) == (172u << 4) + 1) return true;                 // 172.16/12
  if ((a >> 16) == (192u << 8) + 168) return true;               // 192.168/16
  if ((a >> 16) == (169u << 8) + 254) return true;               // link-local
  if ((a >> 28) == 14) return true;                              // multicast 224/4
  if (a == 0xffffffffu) return true;                             // broadcast
  return false;
}

bool IsEssentialName(const std::string& name) {
  // Windows core, shell, networking and security-product processes. Blocking
  // one of these breaks the machine's networking or its antivirus, so the
  // table hides them by default and the engine refuses to block them.
  static const char* kEssential[] = {
      "svchost.exe", "lsass.exe", "csrss.exe", "smss.exe", "wininit.exe", "winlogon.exe",
      "services.exe", "dwm.exe", "explorer.exe", "sihost.exe", "taskhostw.exe",
      "runtimebroker.exe", "dllhost.exe", "searchhost.exe", "searchui.exe",
      "startmenuexperiencehost.exe", "shellexperiencehost.exe", "crossdeviceservice.exe",
      "securityhealthservice.exe", "securityhealthhost.exe", "msmpeng.exe", "nissrv.exe",
      "mpdefendercoreservice.exe", "msmpsvc.exe", "mpcmdrun.exe",
      "fontdrvhost.exe", "spoolsv.exe", "dashost.exe", "wlanext.exe", "wmiprvse.exe",
      "system", "registry", "memory compression", "secure system", "idle",
      // OpenProcess failed (protected process, e.g. anti-cheat): we cannot know
      // what it is, so it can never be a blocking target.
      "unknown",
      "shellhost.exe",
      // Kaspersky
      "avp.exe", "avpui.exe", "ksde.exe", "kavfs.exe", "klswd.exe",
      // AMD / Radeon driver stack
      "atieclxx.exe", "atiesrxx.exe", "amdow.exe", "amdrsserv.exe",
      "amdrssrcext.exe", "radeonsoftware.exe",
      // GlassWire firewall service and UI: cutting its service breaks his firewall
      "gwctlsrv.exe", "glasswire.exe",
      // Avast / AVG
      "avastsvc.exe", "avastui.exe", "avgui.exe", "avgsvc.exe",
      // Microsoft Defender extra, Malwarebytes, McAfee, Norton, Bitdefender, ESET
      "mbamservice.exe", "mbamtray.exe", "mcshield.exe", "mfevtps.exe", "masvc.exe",
      "nis.exe", "nortonsecurity.exe", "bdagent.exe", "bdservicehost.exe", "ekrn.exe",
      "egui.exe", "sophossps.exe", "sophoshealth.exe",
  };
  for (const char* e : kEssential) {
    if (name == e) return true;
  }
  return false;
}

// Tunnels are infrastructure, not applications. A VPN, the voice fix, a
// WireGuard client: these carry the connection that everything else uses, so
// FlowLock never narrows them, never blocks them, and keeps their packets out of
// its capture filter entirely. That is what lets the voice fix connect while
// FlowLock runs, and what keeps the VPN out of Game Mode's way.
bool IsTunnelProcess(const std::string& name) {
  static const char* kTunnels[] = {
      "talku.exe", "talku-cli.exe", "wstunnel.exe",
      "wireguard.exe", "wireguard-go.exe", "wg.exe",
      "openvpn.exe", "openvpn-gui.exe", "ovpnhelper.exe",
      "vpngate.exe", "vpngate-client.exe", "softether.exe", "vpnclient.exe", "vpnui.exe",
  };
  for (const char* e : kTunnels)
    if (name == e) return true;
  // A tunnel that ships under a vendor name: anything calling itself a VPN, a
  // tunnel or a WireGuard/Wintun client is treated as one. A game is never
  // narrowed anyway, so a name match here costs nothing and keeps a new client
  // from being cut the day it appears.
  return name.find("vpn") != std::string::npos || name.find("tunnel") != std::string::npos ||
         name.find("wireguard") != std::string::npos || name.find("wintun") != std::string::npos;
}

bool IsGameCompanion(const std::string& name) {
  // What a game cannot stay online without: its anti-cheat services and its
  // platform session. Cutting one of these kills the game itself — vgc.exe
  // (Riot Vanguard) losing its connection is what took Valorant down.
  static const char* kComp[] = {
      "vgc.exe", "vgtray.exe", "riotclientservices.exe", "riotclientux.exe",
      "riotclientuxrender.exe", "riotclientcrashhandler.exe", "riot client.exe",
      "beservice.exe", "beservice_fn.exe",
      "easyanticheat.exe", "easyanticheat_eos.exe", "eac_launcher.exe",
  };
  for (const char* c : kComp) {
    if (name == c) return true;
  }
  return false;
}

// ------------------------------------------------------------ Save Mode: the
// Windows Update half. Delivery Optimization is the component that downloads
// updates, and it has a documented bandwidth setting of its own. Capping it is
// a setting change, not a service stop: updates still download, just at the
// rate Save Mode sets, and stopping puts the value back exactly as it was -
// including the case where it was not set at all.
namespace {
const wchar_t* kDoKey = L"SOFTWARE\\Policies\\Microsoft\\Windows\\DeliveryOptimization";
const wchar_t* kDoValue = L"DOMaxBackgroundDownloadBandwidth";

bool DoRead(bool& existed, uint32_t& value) {
  existed = false;
  value = 0;
  DWORD type = 0, bytes = sizeof(DWORD), data = 0;
  const LSTATUS st = RegGetValueW(HKEY_LOCAL_MACHINE, kDoKey, kDoValue,
                                  RRF_RT_REG_DWORD, &type, &data, &bytes);
  if (st == ERROR_FILE_NOT_FOUND || st == ERROR_PATH_NOT_FOUND) return true;  // not set: a real answer
  if (st != ERROR_SUCCESS) return false;
  existed = true;
  value = (uint32_t)data;
  return true;
}

bool DoWrite(uint32_t value) {
  HKEY k = nullptr;
  if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kDoKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) !=
      ERROR_SUCCESS)
    return false;
  const DWORD data = (DWORD)value;
  const LSTATUS st = RegSetValueExW(k, kDoValue, 0, REG_DWORD, (const BYTE*)&data, sizeof data);
  RegCloseKey(k);
  return st == ERROR_SUCCESS;
}

bool DoDelete() {
  const LSTATUS st = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kDoKey, kDoValue);
  return st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND;
}
}  // namespace

std::string Engine::saverInFront() const {
  std::lock_guard<std::mutex> lk(saverMu_);
  return saverFg_;
}

std::vector<std::string> Engine::chokeExempt() {
  std::vector<std::string> out;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_) {
    auto& p = kv.second;
    if (!p->named.load(std::memory_order_acquire)) continue;
    if (p->choke.load(std::memory_order_relaxed) != 1) continue;
    if (p->name == "flowlock.exe") continue;  // it is the one doing the cutting
    // The floor is not a list he has to read: it is the machine staying alive,
    // and the page says so in its own line. What the list names is the programs
    // that got through by his rule.
    if (IsEssentialName(p->name) || IsGameCompanion(p->name) || IsTunnelProcess(p->name)) continue;
    if (p->name == "unknown") continue;
    out.push_back(p->name);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

std::vector<std::string> Engine::chokeCutNames() {
  std::vector<std::string> out;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_) {
    auto& p = kv.second;
    if (p->choke.load(std::memory_order_relaxed) != 2) continue;
    if (p->name.empty() || p->name == "unknown" || p->name == "flowlock.exe") continue;
    out.push_back(p->name);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

int Engine::chokeCut() {
  int n = 0;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_) {
    if (kv.second->choke.load(std::memory_order_relaxed) == 2) n++;
  }
  return n;
}

void Engine::syncSaverDo(bool on, int slowKB) {
  if (on == doApplied_ && (!on || slowKB == doAppliedKB_)) return;
  if (on) {
    bool existed = false;
    uint32_t current = 0;
    if (!DoRead(existed, current)) {
      saverDoState_ = 2;  // Windows would not even tell us what it had
      doApplied_ = false;
      return;
    }
    saver::DoPrior prior;
    prior.existed = existed;
    prior.value = current;
    {
      std::lock_guard<std::mutex> lk(cfg_.m);
      cfg_.doPrior = saver::EncodeDoPrior(prior);
      cfg_.dirty = true;
    }
    const uint32_t want = (uint32_t)std::max(8, slowKB);
    if (!DoWrite(want)) {
      // Managed machines can refuse this. The apps half carries on and the page
      // says the update half was not accepted, rather than pretending.
      saverDoState_ = 2;
      doApplied_ = false;
      return;
    }
    saverDoKB_ = want;
    saverDoState_ = 1;
    doApplied_ = true;
    doAppliedKB_ = slowKB;
  } else {
    std::string prior;
    {
      std::lock_guard<std::mutex> lk(cfg_.m);
      prior = cfg_.doPrior;
    }
    if (!prior.empty()) {
      saver::DoPrior p2;
      if (saver::DecodeDoPrior(prior, p2)) {
        if (p2.existed) DoWrite(p2.value);
        else DoDelete();
      }
      std::lock_guard<std::mutex> lk(cfg_.m);
      cfg_.doPrior.clear();
      cfg_.dirty = true;
    }
    saverDoState_ = 0;
    saverDoKB_ = 0;
    doApplied_ = false;
    doAppliedKB_ = 0;
  }
}

void Engine::restoreSaverDoOnStart() {
  std::string prior;
  {
    std::lock_guard<std::mutex> lk(cfg_.m);
    prior = cfg_.doPrior;
  }
  if (prior.empty()) return;
  saver::DoPrior p2;
  if (saver::DecodeDoPrior(prior, p2)) {
    if (p2.existed) DoWrite(p2.value);
    else DoDelete();
  }
  std::lock_guard<std::mutex> lk(cfg_.m);
  cfg_.doPrior.clear();
  cfg_.dirty = true;
}

bool Engine::start(std::string& err) {
  st("start: enter");
  // A start asked of an engine that is already running is not a second engine.
  // This app starts the engine at launch and the page asks it to start again on
  // its first screen, so the same Engine got start() twice. The second call
  // spawned a second set of threads over the first, and assigning over a
  // joinable std::thread ends the process: that is the 0xC0000409 that killed
  // the window a few hundred milliseconds after the page drew. The answer to a
  // start on a running engine is yes, because it is running.
  if (running_.load()) {
    st("start: already running");
    return true;
  }
  // A launch that finds Save Mode's marker puts the Delivery Optimization value
  // back before anything else runs: a limiter that outlives the window it was
  // switched on from is not acceptable, crash or no crash.
  restoreSaverDoOnStart();
  st("start: saver restored");
  DWORD openErr = 0;
  st("start: opening flow tap");
  HANDLE f = OpenWithRetry("true", WINDIVERT_LAYER_FLOW, -1000,
                           WINDIVERT_FLAG_SNIFF | WINDIVERT_FLAG_RECV_ONLY, openErr);
  if (f == INVALID_HANDLE_VALUE) {
    DWORD e = openErr;
    err = "WinDivertOpen(flow) failed, error " + std::to_string(e) +
          (e == 5 ? " (run as Administrator)" : e == 2 ? " (WinDivert64.sys missing next to the exe)" : "");
    return false;
  }
  st("start: flow tap open");
  // Passive tap only: copies of packets for the speed counters. Real packets
  // never wait for FlowLock here, so an idle app cannot add ping. The
  // intercept handle opens only while there is narrowing to enforce (game
  // mode pressed, an app blocked or limited, ping guard actively clamping).
  HANDLE s = OpenWithRetry("!loopback and (tcp or udp)", WINDIVERT_LAYER_NETWORK, -999,
                           WINDIVERT_FLAG_SNIFF | WINDIVERT_FLAG_RECV_ONLY, openErr);
  if (s == INVALID_HANDLE_VALUE) {
    DWORD e = openErr;
    WinDivertClose(f);
    err = "WinDivertOpen(network) failed, error " + std::to_string(e);
    return false;
  }
  flow_ = f;
  st("start: network tap open");
  SetParamChecked(s, WINDIVERT_PARAM_QUEUE_LENGTH, 4096);
  SetParamChecked(s, WINDIVERT_PARAM_QUEUE_TIME, 200);
  running_ = true;
  st("start: params set, running");
  timeBeginPeriod(1);  // 1ms scheduling granularity for the pacing threads
  // Keep Windows from parking this process on slow E-cores: packet handling
  // must not inherit background scheduling.
  {
    PROCESS_POWER_THROTTLING_STATE pt{};
    pt.Version = 1;
    pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pt.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof(pt));
  }
  sniff_ = s;
  sniffOn_ = true;
  st("start: refreshing fallback table");
  refreshFallback();
  st("start: fallback refreshed, spawning threads");
  // Belt and braces: a joinable thread here would end the process rather than
  // fail, so it is never assigned over.
  if (!sniffThread_.joinable()) sniffThread_ = std::thread(&Engine::sniffLoop, this);
  threads_.emplace_back(&Engine::flowLoop, this);
  threads_.emplace_back(&Engine::pumpLoop, this);
  threads_.emplace_back(&Engine::controlLoop, this);
  threads_.emplace_back(&Engine::pingLoop, this);
  threads_.emplace_back(&Engine::resolveLoop, this);
  hookThread_ = std::thread(&Engine::winEventLoop, this);
  st("start: threads spawned");
  return true;
}

void Engine::stop() {
  bool was = running_.exchange(false);
  // The frame-event session is a machine-wide ETW session: if it is not stopped
  // here it keeps running after the app is gone.
  sensors::StopFrameTiming();
  sensors::StopSensors();
  interceptOn_ = false;
  sniffOn_ = false;
  timeEndPeriod(1);
  resCv_.notify_all();
  while (activeSends_.load() > 0) Sleep(0);
  {
    std::lock_guard<std::mutex> tk(tapMu_);
    // Shut the handles down before closing them: a thread sitting in
    // WinDivertRecv must be released first, or the stop waits on a handle that
    // is still intercepting packets. That wait is the machine losing internet.
    if (net_) {
      WinDivertShutdown((HANDLE)net_, WINDIVERT_SHUTDOWN_BOTH);
      WinDivertClose((HANDLE)net_);
      net_ = nullptr;
    }
    if (sniff_) {
      WinDivertShutdown((HANDLE)sniff_, WINDIVERT_SHUTDOWN_BOTH);
      WinDivertClose((HANDLE)sniff_);
      sniff_ = nullptr;
    }
    if (flow_) {
      WinDivertShutdown((HANDLE)flow_, WINDIVERT_SHUTDOWN_BOTH);
      WinDivertClose((HANDLE)flow_);
      flow_ = nullptr;
    }
  }
  for (auto& t : threads_)
    if (t.joinable()) t.join();
  threads_.clear();
  {
    std::lock_guard<std::mutex> lk(measureMu_);
    if (measureThread_.joinable()) measureThread_.join();
  }
  if (was) {
    saveQuotaUsage();
    flushStats();
  }
  if (netThread_.joinable()) netThread_.join();
  if (sniffThread_.joinable()) sniffThread_.join();
  // The light-mode thread removes its own firewall rules and QoS policies before
  // it ends, on the same thread that created them.
  if (lightThread_.joinable()) lightThread_.join();
  lightRules_.reset();
  if (hookThread_.joinable()) {
    if (hookTid_) PostThreadMessageW(hookTid_, WM_QUIT, 0, 0);
    hookThread_.join();
  }
  (void)was;
}

bool Engine::startLight(std::string& err) {
  // Same rule as start(): an engine that is already running stays as it is.
  if (running_.load()) return true;
  light_ = true;
  restoreSaverDoOnStart();
  // Check up front that Windows Firewall can be used, so the interface can say
  // why light mode is not running instead of failing silently.
  {
    LightRules probe;
    if (!probe.open(err)) {
      light_ = false;
      return false;
    }
    probe.purgeAll();
    probe.close();
  }
  running_ = true;
  refreshFallback();
  threads_.emplace_back(&Engine::controlLoop, this);
  threads_.emplace_back(&Engine::pingLoop, this);
  threads_.emplace_back(&Engine::resolveLoop, this);
  lightThread_ = std::thread(&Engine::lightLoop, this);
  return true;
}

std::string Engine::lightError() {
  std::lock_guard<std::mutex> lk(lightErrMu_);
  return lightErr_;
}

std::string Engine::lightWantList() {
  std::lock_guard<std::mutex> lk(lightErrMu_);
  return lightWant_;
}

// Light mode: turn the current policy into Windows Firewall block rules and
// Windows QoS upload limits. No packet ever passes through FlowLock here.
void Engine::lightLoop() {
  auto rules = std::make_unique<LightRules>();
  std::string err;
  if (!rules->open(err)) {
    std::lock_guard<std::mutex> lk(lightErrMu_);
    lightErr_ = err;
    return;
  }
  // Anything left over from a previous run that ended badly goes now.
  rules->purgeAll();
  {
    std::lock_guard<std::mutex> lk(lightErrMu_);
    lightErr_.clear();
  }
  lightRules_ = std::move(rules);
  auto lastApply = Clock::now();
  while (running_) {
    for (int i = 0; i < 10 && running_; i++) Sleep(100);
    if (!running_) break;
    auto now = Clock::now();
    if (std::chrono::duration<double>(now - lastApply).count() < 1.0) continue;
    lastApply = now;
    std::shared_ptr<const Policy> pol;
    {
      std::lock_guard<std::mutex> lk(polMu_);
      pol = policy_;
    }
    if (!pol) continue;

    std::set<std::string> wantBlock;
    std::map<std::string, long long> wantUp;
    std::vector<std::shared_ptr<Proc>> list;
    {
      std::lock_guard<std::mutex> lk(procMu_);
      for (auto& kv : procs_) list.push_back(kv.second);
    }
    for (auto& p : list) {
      if (p->path.empty() || p->name == "flowlock.exe") continue;
      Rule r;
      auto it = pol->rules.find(p->name);
      if (it != pol->rules.end()) r = it->second;
      bool game = pol->games.count(p->name) > 0;
      std::string lp = Lower(p->path);
      if ((r.block && !IsEssentialName(p->name) && !IsTunnelProcess(p->name)) || (panic_ && !game)) {
        wantBlock.insert(lp);
      } else if (r.upKB > 0) {
        wantUp[lp] = (long long)r.upKB * 1024 * 8;
      }
    }
    // Game mode and panic mute: cut what is online right now, except the game
    // and the allowed apps. System components under \Windows\ are left alone.
    if (pol->engaged || panic_) {
      std::unordered_set<uint32_t> pids;
      {
        std::lock_guard<std::mutex> lk(fbMu_);
        for (auto& kv : fallback_) pids.insert(kv.second);
      }
      for (uint32_t pid : pids) {
        if (pid <= 4 || pid == selfPid_) continue;
        std::string path = ExePathFromPid(pid);
        if (path.empty()) continue;
        std::string lp = Lower(path);
        std::string name = ExeNameFromPid(pid);
        if (name == "flowlock.exe") continue;
        // Fail safe: nothing in the games list is ever cut. Detection can
        // latch onto a bootstrapper (valorant.exe); the real game must keep
        // its network even when engagement names the wrong process.
        if (pol->games.count(name)) continue;
        if (pol->allow.count(name)) continue;
        if (!pol->engagedGame.empty() && name == pol->engagedGame) continue;
        if (IsEssentialName(name)) continue;                                     // system and security
        if (IsGameCompanion(name)) continue;                                     // anti-cheat, platform session
        if (IsTunnelProcess(name)) continue;                                     // a VPN or the voice fix: its tunnel is not an app to cut
        if (lp.find("\\windows\\") != std::string::npos) continue;             // system components
        if (lp.find("\\programdata\\microsoft\\") != std::string::npos) continue;  // Defender and friends
        if (pol->strictCut || panic_) wantBlock.insert(lp);
        else wantUp[lp] = (long long)std::max<uint64_t>(pol->bgBytes, 1024) * 8;
      }
    }
    // Ping Guard in this mode: no packet passes through FlowLock and Windows QoS
    // can only limit what an app sends, so the guard slows the upload of
    // everything that is not the game, an allowed app or Windows itself. The
    // download side of the clamp needs the driver.
    if (pol->pingGuard && pingActive_) {
      std::unordered_set<uint32_t> pids;
      {
        std::lock_guard<std::mutex> lk(fbMu_);
        for (auto& kv : fallback_) pids.insert(kv.second);
      }
      for (uint32_t pid : pids) {
        if (pid <= 4 || pid == selfPid_) continue;
        std::string path = ExePathFromPid(pid);
        if (path.empty()) continue;
        std::string lp = Lower(path);
        std::string name = ExeNameFromPid(pid);
        if (name == "flowlock.exe") continue;
        if (pol->games.count(name) || pol->allow.count(name)) continue;
        if (!pol->engagedGame.empty() && name == pol->engagedGame) continue;
        if (IsEssentialName(name) || IsGameCompanion(name)) continue;
        if (lp.find("\\windows\\") != std::string::npos) continue;
        if (lp.find("\\programdata\\microsoft\\") != std::string::npos) continue;
        if (wantBlock.count(lp)) continue;
        wantUp[lp] = (long long)std::max<uint64_t>(pol->bgBytes, 1024) * 8;
      }
    }
    {
      std::lock_guard<std::mutex> lk(lightErrMu_);
      lightWant_.clear();
      for (const auto& p : wantBlock) {
        if (!lightWant_.empty()) lightWant_ += "; ";
        lightWant_ += p;
      }
    }
    lightRules_->setBlocked(wantBlock, err);
    lightRules_->setThrottled(wantUp, err);
    lightBlocked_ = (int)lightRules_->blocked().size();
    lightThrottle_ = (int)lightRules_->throttled().size();
    if (!err.empty()) {
      std::lock_guard<std::mutex> lk(lightErrMu_);
      lightErr_ = err;
    }
  }
  if (lightRules_) {
    lightRules_->purgeAll();
    lightRules_->close();
  }
}

// Set from the WinEvent hook thread the moment the window in front changes. The
// control loop refreshes its process list then, instead of waiting out its
// polling interval: alt-tabbing into a game used to take up to a full cycle to
// be noticed. One engine per process, so one counter.
static std::atomic<uint32_t> g_fgSerial{0};

void CALLBACK OnForegroundWinEvent(HWINEVENTHOOK, DWORD event, HWND, LONG, LONG, DWORD, DWORD) {
  if (event == EVENT_SYSTEM_FOREGROUND) g_fgSerial.fetch_add(1, std::memory_order_relaxed);
}

// Is the process behind a flow still there? OpenProcess on a live PID we are
// not allowed to query fails with access-denied, which still proves it exists.
static bool PidAlive(uint32_t pid) {
  if (pid <= 4) return false;
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return GetLastError() == ERROR_ACCESS_DENIED;
  DWORD code = 0;
  bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
  CloseHandle(h);
  return alive;
}

void Engine::flowLoop() {
  st("thread: flowLoop");
  WINDIVERT_ADDRESS addr;
  while (running_) {
    if (!WinDivertRecv((HANDLE)flow_, nullptr, 0, nullptr, &addr)) {
      if (!running_) break;
      Sleep(5);
      continue;
    }
    // WinDivert reports every port in network byte order; the packet path
    // converts with WinDivertHelperNtohs before it looks a flow up. Without the
    // same conversion here the two key spaces never met, so this table was dead
    // weight and every lookup fell through to the slower port table.
    const uint16_t fl = WinDivertHelperNtohs(addr.Flow.LocalPort);
    const uint16_t fr = WinDivertHelperNtohs(addr.Flow.RemotePort);
    uint64_t key = ((uint64_t)addr.Flow.Protocol << 32) | ((uint64_t)fl << 16) | (uint64_t)fr;
    std::lock_guard<std::mutex> lk(flowMu_);
    if (addr.Event == WINDIVERT_EVENT_FLOW_ESTABLISHED) {
      // The remote address is kept with the entry: a local port reused by a
      // different connection must not inherit this process. IPv6 flows carry
      // the address across four words, so they are stored as unknown.
      uint32_t remote = (addr.Flow.RemoteAddr[1] || addr.Flow.RemoteAddr[2] || addr.Flow.RemoteAddr[3])
                            ? 0u
                            : WinDivertHelperNtohl(addr.Flow.RemoteAddr[0]);
      uint64_t remote6 = 0;
      {
        const uint8_t* a = (const uint8_t*)addr.Flow.RemoteAddr;
        uint64_t h = 1469598103934665603ull;
        for (int b = 0; b < 16; b++) {
          h ^= a[b];
          h *= 1099511628211ull;
        }
        remote6 = h;
      }
      FlowEntry fe;
      fe.pid = addr.Flow.ProcessId;
      fe.remote = remote;
      fe.remote6 = remote6;
      fe.seen = Clock::now();
      flows_[key] = fe;
      // Identify the process now, before its first packet needs a decision.
      queueResolve(addr.Flow.ProcessId);
    } else if (addr.Event == WINDIVERT_EVENT_FLOW_DELETED) {
      flows_.erase(key);
    }
  }
}

uint32_t Engine::lookupPid(uint8_t proto, uint16_t lport, uint16_t rport, uint32_t remote,
                           uint64_t remote6) {
  {
    uint64_t key = ((uint64_t)proto << 32) | ((uint64_t)lport << 16) | rport;
    std::lock_guard<std::mutex> lk(flowMu_);
    auto it = flows_.find(key);
    if (it != flows_.end()) {
      FlowEntry& f = it->second;
      if (f.remote6 && remote6 && f.remote6 != remote6) {
        // Same ports, a different IPv6 server: this entry is another connection.
        flows_.erase(it);
      } else if (f.remote && remote && f.remote != remote) {
        // Same local port and port pair, a different server: this entry belongs
        // to a connection that is already gone.
        flows_.erase(it);
      } else {
        f.seen = Clock::now();  // traffic proves it is still this connection
        return f.pid;
      }
    }
  }
  std::lock_guard<std::mutex> lk(fbMu_);
  auto it = fallback_.find(((uint32_t)proto << 16) | lport);
  return it != fallback_.end() ? it->second : 0;
}

std::shared_ptr<Engine::Proc> Engine::getProc(uint32_t pid) {
  {
    std::lock_guard<std::mutex> lk(procMu_);
    auto it = procs_.find(pid);
    if (it != procs_.end()) return it->second;
  }
  auto p = std::make_shared<Proc>();
  p->pid = pid;
  // Never identify the exe on the packet path: OpenProcess and image-path
  // queries cost milliseconds (more under antivirus), and while the packet
  // thread waits, every packet on the machine queues - that queueing is ping.
  // A new process is "unknown" (never narrowed, full speed) until controlLoop
  // identifies it on its own thread.
  p->name = "unknown";
  p->path = "";
  p->lastActive = Clock::now();
  std::shared_ptr<const Policy> pol;
  {
    std::lock_guard<std::mutex> lk(polMu_);
    pol = policy_;
  }
  if (pol) applyPolicy(*p, *pol, pingActive_);
  queueResolve(pid);
  std::lock_guard<std::mutex> lk(procMu_);
  auto res = procs_.emplace(pid, p);
  return res.first->second;
}

void Engine::queueResolve(uint32_t pid) {
  {
    std::lock_guard<std::mutex> lk(resMu_);
    resolveQueue_.push_back(pid);
  }
  resCv_.notify_one();
}

// Windows already knows the instant the front window changes; polling for it was
// what made game detection lag. The hook is out-of-context, so it delivers to
// this thread's queue and never runs our code inside another process.
void Engine::winEventLoop() {
  st("thread: winEventLoop");
  hookTid_ = GetCurrentThreadId();
  HWINEVENTHOOK h = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                   OnForegroundWinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
  if (!h) return;  // no hook: the polled path is still there and still correct
  MSG msg;
  while (running_ && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  UnhookWinEvent(h);
  hookTid_ = 0;
}

// Event-driven identification: flow events and first packets land here within
// milliseconds, so a new background app is classified almost immediately.
void Engine::resolveLoop() {
  st("thread: resolveLoop");
  while (running_) {
    uint32_t pid = 0;
    {
      std::unique_lock<std::mutex> lk(resMu_);
      resCv_.wait(lk, [&] { return !resolveQueue_.empty() || !running_.load(); });
      if (!running_) return;
      pid = resolveQueue_.front();
      resolveQueue_.pop_front();
    }
    std::shared_ptr<Proc> p;
    {
      std::lock_guard<std::mutex> lk(procMu_);
      auto it = procs_.find(pid);
      if (it == procs_.end()) continue;
      p = it->second;
    }
    if (p->named.load(std::memory_order_acquire)) continue;
    // The queries cost milliseconds; they run without the lock. Only the
    // publish takes it, so every reader that holds procMu_ sees a whole name.
    std::string nm = ExeNameFromPid(pid);
    std::string pt = ExePathFromPid(pid);
    {
      std::lock_guard<std::mutex> lk(procMu_);
      if (p->named.load(std::memory_order_relaxed)) continue;
      p->name = nm;
      p->path = pt;
      p->named.store(true, std::memory_order_release);
    }
    std::shared_ptr<const Policy> pol;
    {
      std::lock_guard<std::mutex> lk(polMu_);
      pol = policy_;
    }
    if (pol) applyPolicy(*p, *pol, pingActive_);
    dirtyTick_ = true;
  }
}

void Engine::sendPacket(const char* data, unsigned len, void* addr) {
  // Flag-counter handshake with closeIntercept: a sender registers before it
  // re-checks the flag, so closeIntercept can only pass zero when every
  // registered sender already saw the flag down. No send ever races the close.
  activeSends_.fetch_add(1);
  if (interceptOn_.load() && net_)
    WinDivertSend((HANDLE)net_, data, len, nullptr, (const WINDIVERT_ADDRESS*)addr);
  activeSends_.fetch_sub(1);
}

// Swap the passive tap to a new filter. tapMu_ held by the caller.
void Engine::swapSniff(const std::string& filter) {
  sniffOn_ = false;
  if (sniff_) {
    WinDivertClose((HANDLE)sniff_);
    sniff_ = nullptr;
  }
  if (sniffThread_.joinable()) sniffThread_.join();
  if (!running_) return;
  HANDLE s = WinDivertOpen(filter.c_str(), WINDIVERT_LAYER_NETWORK, -999,
                           WINDIVERT_FLAG_SNIFF | WINDIVERT_FLAG_RECV_ONLY);
  if (s == INVALID_HANDLE_VALUE) return;  // stats lost, traffic untouched
  SetParamChecked(s, WINDIVERT_PARAM_QUEUE_LENGTH, 4096);
  SetParamChecked(s, WINDIVERT_PARAM_QUEUE_TIME, 200);
  sniff_ = s;
  sniffOn_ = true;
  sniffBroken_ = false;
  sniffThread_ = std::thread(&Engine::sniffLoop, this);
}

// Open (or replace) the intercept handle. tapMu_ held by the caller. Tight
// queues on purpose: packets waiting here belong to policed apps only (the
// game never matches the filter), so buffering them long would just be delay.
void Engine::openInterceptLocked(const std::string& filter) {
  // Drain first. The queue is emptied by the running loop while it is still
  // intercepting, so replacing the filter does not swallow the packets of a
  // connection that is in the middle of a handshake - which is what left the
  // voice fix's tunnel retrying Connect forever. The queue time is 100 ms (the
  // driver's floor, see SetParamChecked), so a wait of 150 ms leaves nothing
  // behind to lose.
  if (interceptOn_) Sleep(150);
  // The new handle is opened BEFORE the old one is closed. Closing first left a
  // hole of about a second, and every packet that crossed it went unpoliced: a
  // blocked program measured 0 bytes for fifteen seconds and then 1,802,240
  // bytes in the twelve after, which is exactly one filter rebuild. With the new
  // handle already open, the packets that arrive during the swap wait in its
  // queue instead of passing.
  DWORD openErr2 = 0;
  HANDLE n = OpenWithRetry(filter.c_str(), WINDIVERT_LAYER_NETWORK, 0, 0, openErr2);
  if (n == INVALID_HANDLE_VALUE && filter != kPlainFilter)
    n = WinDivertOpen(kPlainFilter, WINDIVERT_LAYER_NETWORK, 0, 0);  // fall back to the full filter
  if (n == INVALID_HANDLE_VALUE) return;  // fail open: keep the old handle running
  interceptOn_ = false;
  while (activeSends_.load() > 0) Sleep(0);
  if (net_) {
    WinDivertClose((HANDLE)net_);
    net_ = nullptr;
  }
  if (netThread_.joinable()) netThread_.join();
  SetParamChecked(n, WINDIVERT_PARAM_QUEUE_LENGTH, 512);
  const UINT64 qt = SetParamChecked(n, WINDIVERT_PARAM_QUEUE_TIME, 100);
  SetParamChecked(n, WINDIVERT_PARAM_QUEUE_SIZE, 2097152);
  netQueueTimeMs_.store((int)qt);
  net_ = n;
  interceptOn_ = true;
  netBroken_ = false;
  netThread_ = std::thread(&Engine::netLoop, this);
}

// The intercept exists only while there is narrowing to enforce, and its
// filter always excludes the local ports of never-narrowed processes (the
// game, anti-cheat companions, allowed apps, the unidentified): those packets
// are permitted inside the driver and never wait for the app, even with game
// mode on. A second passive tap on exactly those ports keeps their speed
// counters. Closing is hysteretic (15s) so a flapping policy cannot churn the
// driver and drop queued packets.
void Engine::ensureNetwork(bool want, const std::string& portsKey, const std::string& incF,
                           const std::string& excF) {
  auto now = Clock::now();
  if (want) lastWantAt_ = now;
  std::lock_guard<std::mutex> tk(tapMu_);
  if (want) {
    if (interceptOn_ && portsKey == activePortsKey_) return;
    // Filter rebuilds swap handles and drop queued packets: at most one per 3s.
    if (interceptOn_ && std::chrono::duration<double>(now - lastFilterChange_).count() < 3.0) return;
    swapSniff(incF.empty() ? kPlainFilter : incF);
    openInterceptLocked(excF);

    activePortsKey_ = portsKey;
    lastFilterChange_ = now;
    if ((!sniff_ || sniffBroken_) && !net_) swapSniff(kPlainFilter);
    return;
  }
  if (!interceptOn_) {
    if (!sniff_ || sniffBroken_) swapSniff(kPlainFilter);
    return;
  }
  if (std::chrono::duration<double>(now - lastWantAt_).count() < 15.0) return;
  // Back to idle: no intercept, one plain passive tap, normal priority.
  interceptOn_ = false;
  while (activeSends_.load() > 0) Sleep(0);
  if (net_) {
    WinDivertClose((HANDLE)net_);
    net_ = nullptr;
  }
  if (netThread_.joinable()) netThread_.join();
  // Packets queued for the pump belonged to the closing tap: drop them.
  {
    std::lock_guard<std::mutex> pl(pendMu_);
    pending_.clear();
  }
  {
    std::lock_guard<std::mutex> pl2(procMu_);
    for (auto& kv : procs_) {
      std::lock_guard<std::mutex> ql(kv.second->qm);
      for (int d = 0; d < 2; d++) {
        kv.second->lim[d].q.clear();
        kv.second->lim[d].qbytes = 0;
      }
      kv.second->pending = false;
    }
  }
  swapSniff(kPlainFilter);
  activePortsKey_.clear();
}

void Engine::netLoop() {
  // Priority belongs to the thread that reads packets, not to every thread in
  // the process: the window's message pump and the sensor pollers have no
  // business running at high priority, and bumping the whole process starves
  // them. The receive loop is the one that must never be late.
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  std::vector<char> buf(65535 + 128);
  WINDIVERT_ADDRESS addr;
  UINT len = 0;
  int fails = 0;
  while (running_ && interceptOn_) {
    if (!WinDivertRecv((HANDLE)net_, buf.data(), (UINT)buf.size(), &len, &addr)) {
      if (!running_ || !interceptOn_) break;
      if (++fails < kRecvFailsBeforeRebuild) {
        Sleep(1);
        continue;
      }
      // Spinning on a dead handle would burn a core and shaping would stop
      // silently. Drop out; ensureNetwork reopens it on its next tick.
      netBroken_ = true;
      interceptOn_ = false;
      break;
    }
    fails = 0;
    handlePacket(buf.data(), len, &addr);
  }
}

void Engine::sniffLoop() {
  st("thread: sniffLoop");
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  std::vector<char> buf(65535 + 128);
  WINDIVERT_ADDRESS addr;
  UINT len = 0;
  int fails = 0;
  while (running_ && sniffOn_) {
    if (!WinDivertRecv((HANDLE)sniff_, buf.data(), (UINT)buf.size(), &len, &addr)) {
      if (!running_ || !sniffOn_) break;
      if (++fails < kRecvFailsBeforeRebuild) {
        Sleep(1);
        continue;
      }
      sniffBroken_ = true;
      sniffOn_ = false;
      break;
    }
    fails = 0;
    countPacket(buf.data(), len, &addr);
  }
}

// Passive path: count bytes per process, never touch the packet.
void Engine::countPacket(char* data, unsigned len, void* vaddr) {
  WINDIVERT_ADDRESS* addr = (WINDIVERT_ADDRESS*)vaddr;
  PWINDIVERT_IPHDR ip = nullptr;
  PWINDIVERT_IPV6HDR ip6 = nullptr;
  UINT8 proto = 0;
  PWINDIVERT_TCPHDR tcp = nullptr;
  PWINDIVERT_UDPHDR udp = nullptr;
  WinDivertHelperParsePacket(data, len, &ip, &ip6, &proto, nullptr, nullptr, &tcp, &udp, nullptr, nullptr,
                             nullptr, nullptr);
  uint16_t src = 0, dst = 0;
  if (tcp) {
    src = WinDivertHelperNtohs(tcp->SrcPort);
    dst = WinDivertHelperNtohs(tcp->DstPort);
  } else if (udp) {
    src = WinDivertHelperNtohs(udp->SrcPort);
    dst = WinDivertHelperNtohs(udp->DstPort);
  } else {
    return;
  }
  if (ip && tunnelmask::IsOuter(WinDivertHelperNtohl(ip->SrcAddr), WinDivertHelperNtohl(ip->DstAddr))) return;
  bool outbound = addr->Outbound != 0;
  uint16_t lport = outbound ? src : dst;
  uint16_t rport = outbound ? dst : src;
  if (lport == 53 || rport == 53 || lport == 67 || rport == 67 || lport == 68 || rport == 68) return;
  uint64_t r6 = 0;
  if (ip6) {
    // The same hash the flow layer stores, so an IPv6 flow is matched to its
    // own connection and not to whatever used that local port before it.
    const uint8_t* a = (const uint8_t*)(outbound ? ip6->DstAddr : ip6->SrcAddr);
    uint64_t h = 1469598103934665603ull;
    for (int b = 0; b < 16; b++) {
      h ^= a[b];
      h *= 1099511628211ull;
    }
    r6 = h;
  }
  uint32_t pid = lookupPid(proto, lport, rport,
                             ip ? WinDivertHelperNtohl(outbound ? ip->DstAddr : ip->SrcAddr) : 0, r6);
  if (pid <= 4 || pid == selfPid_) return;
  auto p = getProc(pid);
  (outbound ? p->up : p->down).fetch_add(len, std::memory_order_relaxed);
  // The strip's ping needs the server the game is actually talking to. Only the
  // header is read here, and only for UDP, which is what a match runs on; the
  // module ranks flows by rate and never touches a packet.
  if (udp && ip) {
    const uint32_t sip = WinDivertHelperNtohl(ip->SrcAddr);
    const uint32_t dip = WinDivertHelperNtohl(ip->DstAddr);
    matchping::Observe(pid, lport, rport, outbound ? dip : sip, outbound, GetTickCount64());
  }
  bool lan = ip && IsLanV4(WinDivertHelperNtohl(ip->SrcAddr)) && IsLanV4(WinDivertHelperNtohl(ip->DstAddr));
  if (!lan) (outbound ? p->qUp : p->qDown).fetch_add(len, std::memory_order_relaxed);
}

void Engine::handlePacket(char* data, unsigned len, void* vaddr) {
  WINDIVERT_ADDRESS* addr = (WINDIVERT_ADDRESS*)vaddr;
  PWINDIVERT_IPHDR ip = nullptr;
  PWINDIVERT_IPV6HDR ip6 = nullptr;
  UINT8 proto = 0;
  PWINDIVERT_TCPHDR tcp = nullptr;
  PWINDIVERT_UDPHDR udp = nullptr;
  WinDivertHelperParsePacket(data, len, &ip, &ip6, &proto, nullptr, nullptr, &tcp, &udp, nullptr, nullptr,
                             nullptr, nullptr);
  uint16_t src = 0, dst = 0;
  if (tcp) {
    src = WinDivertHelperNtohs(tcp->SrcPort);
    dst = WinDivertHelperNtohs(tcp->DstPort);
  } else if (udp) {
    src = WinDivertHelperNtohs(udp->SrcPort);
    dst = WinDivertHelperNtohs(udp->DstPort);
  } else {
    sendPacket(data, len, addr);
    return;
  }
  if (ip && tunnelmask::IsOuter(WinDivertHelperNtohl(ip->SrcAddr), WinDivertHelperNtohl(ip->DstAddr))) {
    // The tunnel's own encrypted copy: not an app's traffic, never counted or shaped.
    sendPacket(data, len, addr);
    return;
  }
  bool outbound = addr->Outbound != 0;
  uint16_t lport = outbound ? src : dst;
  uint16_t rport = outbound ? dst : src;
  if (lport == 53 || rport == 53 || lport == 67 || rport == 67 || lport == 68 || rport == 68) {
    // never touch DNS, and never touch DHCP: the lease has to survive a game session
    sendPacket(data, len, addr);
    return;
  }
  // Loopback and link-local are the machine talking to itself, not an app
  // reaching the internet, so the choke never touches them.
  if (chokeOn_.load(std::memory_order_relaxed)) {
    bool local = false;
    if (ip) {
      const uint32_t s4 = WinDivertHelperNtohl(ip->SrcAddr), d4 = WinDivertHelperNtohl(ip->DstAddr);
      local = (s4 >> 24) == 127u || (d4 >> 24) == 127u || (s4 >> 16) == 0xA9FEu || (d4 >> 16) == 0xA9FEu;
    } else if (ip6) {
      // ::1 and fe80::/10 are the same idea on the other stack, and a choke that
      // cuts them cuts the machine talking to itself.
      const uint8_t* sa = (const uint8_t*)ip6->SrcAddr;
      const uint8_t* da = (const uint8_t*)ip6->DstAddr;
      auto loop6 = [](const uint8_t* a) {
        for (int i = 0; i < 15; i++)
          if (a[i] != 0) return false;
        return a[15] == 1;
      };
      local = loop6(sa) || loop6(da) || (sa[0] == 0xFE && (sa[1] & 0xC0) == 0x80) ||
              (da[0] == 0xFE && (da[1] & 0xC0) == 0x80);
    }
    if (local) {
      sendPacket(data, len, addr);
      return;
    }
  }
  uint64_t r6 = 0;
  if (ip6) {
    // The same hash the flow layer stores, so an IPv6 flow is matched to its
    // own connection and not to whatever used that local port before it.
    const uint8_t* a = (const uint8_t*)(outbound ? ip6->DstAddr : ip6->SrcAddr);
    uint64_t h = 1469598103934665603ull;
    for (int b = 0; b < 16; b++) {
      h ^= a[b];
      h *= 1099511628211ull;
    }
    r6 = h;
  }
  uint32_t pid = lookupPid(proto, lport, rport,
                             ip ? WinDivertHelperNtohl(outbound ? ip->DstAddr : ip->SrcAddr) : 0, r6);
  if (pid == 0) {
    // A packet with no owner is passed, which is right for a program nobody has
    // asked anything of - but it is also the shape of a leak: a blocked program
    // that opened a new connection was unattributed until the connection table
    // was next read, and its first packets went through. That cost 3,231,744
    // bytes inside a measuring window with the intercept open the whole time.
    // The table is read here, at most ten times a second, and the lookup tried
    // once more before the packet is passed.
    const long long nowMs = (long long)GetTickCount64();
    long long last = lastFbForceMs_.load(std::memory_order_relaxed);
    if (nowMs - last > 100 &&
        lastFbForceMs_.compare_exchange_strong(last, nowMs, std::memory_order_relaxed)) {
      refreshFallback();
      pid = lookupPid(proto, lport, rport,
                      ip ? WinDivertHelperNtohl(outbound ? ip->DstAddr : ip->SrcAddr) : 0, r6);
    }
  }
  if (pid == selfPid_) {
    sendPacket(data, len, addr);
    return;
  }
  // Choke's one door. A flow whose owner the socket layer has not named yet is
  // held for a short window so that the event can land, then let through once
  // and counted - never held twice, never extended. Holding is what stops the
  // handshake of a program that has just been opened from being thrown away.
  if (pid == 0 && chokeOn_.load(std::memory_order_relaxed)) {
    choke::Key k;
    k.remote = ip ? WinDivertHelperNtohl(outbound ? ip->DstAddr : ip->SrcAddr) : 0;
    if (ip6) {
      // An IPv6 flow is a different flow from any IPv4 one, and two of them on
      // the same ports are different flows too.
      uint64_t h = 1469598103934665603ull;
      const uint8_t* a = (const uint8_t*)(outbound ? ip6->DstAddr : ip6->SrcAddr);
      for (int b = 0; b < 16; b++) {
        h ^= a[b];
        h *= 1099511628211ull;
      }
      k.remote6 = h;
    }
    k.lport = lport;
    k.rport = rport;
    k.proto = proto;
    k.outbound = outbound;
    const uint64_t nowMs = GetTickCount64();
    if (chokeGrace_.OnUnknown(k, nowMs) == choke::Hold) {
      bool queued = false;
      {
        std::lock_guard<std::mutex> g(graceMu_);
        if (graceQ_.size() < 512) {
          GracePkt gk;
          gk.data.assign(data, data + len);
          memcpy(gk.addr, addr, sizeof(WINDIVERT_ADDRESS));
          gk.due = nowMs + chokeGrace_.window();
          graceQ_.push_back(std::move(gk));
          queued = true;
        }
      }
      if (queued) return;
    } else {
      // The table counted this flow once, when its window was spent; sending
      // the packet does not count it again.
      sendPacket(data, len, addr);
      return;
    }
  }
  if (pid == 0) pkNoOwner_.fetch_add(1, std::memory_order_relaxed);
  if (pid <= 4) {
    // The machine's own stack: the resolver, the lease, the update service and
    // the security products ride here, and a choke that cuts them leaves a
    // machine that cannot reach anything.
    pkSystem_.fetch_add(1, std::memory_order_relaxed);
    sendPacket(data, len, addr);
    return;
  }
  auto p = getProc(pid);
  if (p->blocked) {
    p->dropped.fetch_add(1, std::memory_order_relaxed);
    pkDropped_.fetch_add(1, std::memory_order_relaxed);
    return;  // dropped
  }
  pkPoliced_.fetch_add(1, std::memory_order_relaxed);
  if (chokeOn_.load(std::memory_order_relaxed) && p->choke.load(std::memory_order_relaxed) == 2) {
    return;  // Choke: this program is not exempt, so it gets nothing
  }
  if (ip) {
    // Remember where this connection goes, for the connection log. No lock and
    // no allocation here: one atomic store into a fixed slot.
    uint64_t fk = ((uint64_t)proto << 32) | ((uint64_t)lport << 16) | rport;
    size_t slot = (size_t)((fk * 11400714819323198485ull) >> 52) & (kRemoteSlots - 1);
    remoteAddrs_[slot].store(WinDivertHelperNtohl(outbound ? ip->DstAddr : ip->SrcAddr),
                             std::memory_order_relaxed);
    remoteKeys_[slot].store(fk, std::memory_order_release);
  }
  (outbound ? p->up : p->down).fetch_add(len, std::memory_order_relaxed);
  {
    bool lan = ip && IsLanV4(WinDivertHelperNtohl(ip->SrcAddr)) && IsLanV4(WinDivertHelperNtohl(ip->DstAddr));
    if (!lan) (outbound ? p->qUp : p->qDown).fetch_add(len, std::memory_order_relaxed);
  }
  {
    // Quota budget on the packet path: past the room the quota left, the packet
    // is dropped, so a fast line cannot run far over between two ticks. The
    // game and the allowed apps never reach this code (they bypass the intercept).
    bool over = false;
    for (int b = 0; b < 3; b++) {
      if (b == 1 && outbound) continue;
      if (b == 2 && !outbound) continue;
      int64_t room = p->qb[b].room.load(std::memory_order_relaxed);
      if (room >= 0 && p->qb[b].spent.fetch_add(len, std::memory_order_relaxed) + len > (uint64_t)room) over = true;
      int64_t mroom = mqb_[b].room.load(std::memory_order_relaxed);
      if (mroom >= 0 && !p->neverNarrow.load(std::memory_order_relaxed) &&
          mqb_[b].spent.fetch_add(len, std::memory_order_relaxed) + len > (uint64_t)mroom)
        over = true;
    }
    if (over) return;
  }
  {
    // Per-connection limits: one rule per connection, matched on the remote
    // address, port and protocol. A game, an allowed app or anything protected
    // is never touched here.
    std::shared_ptr<const Policy> pol;
    {
      std::lock_guard<std::mutex> lk(polMu_);
      pol = policy_;
    }
    if (pol && !pol->conn.empty() && !p->neverNarrow.load(std::memory_order_relaxed)) {
      connlimit::Key k;
      k.remote = ip ? WinDivertHelperNtohl(outbound ? ip->DstAddr : ip->SrcAddr) : 0;
      k.remotePort = rport;
      k.localPort = lport;
      k.proto = proto;
      int ri = p->named.load(std::memory_order_acquire)
                   ? connlimit::MatchIndex(pol->conn, p->name, k)
                   : -1;
      if (ri >= 0) {
        const connlimit::Rule& r = pol->conn[(size_t)ri];
        if (r.block) return;
        uint64_t cap = outbound ? r.upBps : r.downBps;
        if (cap > 0) {
          double nowS = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
          std::lock_guard<std::mutex> cl(connMu_);
          // One budget per rule, shared by every connection it catches.
          if (connBuckets_.over((uint32_t)ri, cap, len, outbound, nowS)) return;
        }
      }
    }
  }
  uint64_t rate = (outbound ? p->limUp : p->limDown).load(std::memory_order_relaxed);
  if (rate == 0) {
    sendPacket(data, len, addr);
    return;
  }
  auto now = Clock::now();
  // The lock covers the decision, never the send. WinDivertSend can block on
  // the driver, and holding a process's limiter across it serialised every
  // other packet of that process behind one slow send.
  bool pass = false, wakePump = false;
  {
    std::lock_guard<std::mutex> lk(p->qm);
    Limiter& L = p->lim[outbound ? 1 : 0];
    double cap = std::max(3000.0, (double)rate * 0.1);
    if (L.last.time_since_epoch().count() == 0) {
      L.last = now;
      L.tokens = cap;
    }
    double dt = std::chrono::duration<double>(now - L.last).count();
    L.last = now;
    L.tokens = std::min(cap, L.tokens + dt * (double)rate);
    if (L.q.empty() && L.tokens > 0) {
      L.tokens -= len;
      pass = true;
    } else {
      // How much traffic may wait. The queue has to hold at least the
      // bandwidth-delay product at the cap plus margin, or the shaper drains
      // between TCP recovery cycles and the sender's offer gets through instead
      // of the cap. 8 KB of inbound queue at 200 KB/s is 40 ms, which sits at or
      // below that product; 0.3 s of the cap does not. The ceiling matters as
      // much as the floor: rate*0.3 alone is unbounded, and at a 10 MB/s cap it
      // would be a 3 MB heap queue per process per direction.
      const size_t capQ = std::min<size_t>(512 * 1024, std::max<size_t>(64 * 1024, (size_t)(rate * 0.3)));
      size_t maxQ = capQ;
      if (L.qbytes + len <= maxQ) {  // past it: tail drop, TCP backs off
        Pkt pk;
        pk.data.assign(data, data + len);
        memcpy(pk.addr, addr, sizeof(WINDIVERT_ADDRESS));
        L.q.push_back(std::move(pk));
        L.qbytes += len;
        wakePump = true;
      }
    }
  }
  if (pass) {
    sendPacket(data, len, addr);
    return;
  }
  if (wakePump) {
    // The flag and the list are guarded by the same lock. Checking the flag
    // under the process lock and pushing under this one let the pump clear the
    // flag in between, which put the same process in the list twice and then
    // erased the copy the pump had not seen.
    std::lock_guard<std::mutex> pl(pendMu_);
    if (!p->pending) {
      p->pending = true;
      pending_.push_back(p);
    }
  }
}

void Engine::pumpLoop() {
  st("thread: pumpLoop");
  // A send that waits here is a packet waiting, so this thread stays above the
  // rest of the process without competing with the receive loop.
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  while (running_) {
    Sleep(3);
    drainGrace();
    std::vector<std::shared_ptr<Proc>> list;
    {
      std::lock_guard<std::mutex> lk(pendMu_);
      list = pending_;
    }
    if (list.empty()) continue;
    auto now = Clock::now();
    std::vector<std::shared_ptr<Proc>> done;
    for (auto& p : list) {
      std::vector<Pkt> out;  // taken under the lock, sent after it
      bool empty = true;
      {
        std::lock_guard<std::mutex> lk(p->qm);
        for (int d = 0; d < 2; d++) {
          Limiter& L = p->lim[d];
          uint64_t rate = (d ? p->limUp : p->limDown).load(std::memory_order_relaxed);
          bool drop = p->blocked;
          double dt = std::chrono::duration<double>(now - L.last).count();
          L.last = now;
          double cap = std::max(3000.0, (double)rate * 0.1);
          L.tokens = std::min(cap, L.tokens + dt * (double)rate);
          while (!L.q.empty() && (rate == 0 || L.tokens > 0 || drop)) {
            Pkt& pk = L.q.front();
            const size_t sz = pk.data.size();
            if (!drop) {
              L.tokens -= (double)sz;
              out.push_back(std::move(pk));
            }
            L.qbytes -= sz;
            L.q.pop_front();
          }
          if (!L.q.empty()) empty = false;
        }
      }
      for (auto& pk : out) sendPacket(pk.data.data(), (unsigned)pk.data.size(), pk.addr);
      if (empty) done.push_back(p);
    }
    if (!done.empty()) {
      std::lock_guard<std::mutex> lk(pendMu_);
      for (auto& d : done) d->pending = false;
      pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                    [&](const std::shared_ptr<Proc>& x) {
                                      return std::find(done.begin(), done.end(), x) != done.end();
                                    }),
                     pending_.end());
      // A packet can arrive between the drain and the flag being cleared. If
      // anything is still queued, it goes back in the list now instead of
      // waiting for the next packet of that program to wake it. The receive
      // path never holds a process lock while taking this one, so the order
      // here cannot deadlock against it.
      for (auto& d : done) {
        bool still = false;
        {
          std::lock_guard<std::mutex> ql(d->qm);
          still = !d->lim[0].q.empty() || !d->lim[1].q.empty();
        }
        if (still && !d->pending) {
          d->pending = true;
          pending_.push_back(d);
        }
      }
    }
  }
}

namespace {
// True when the image sits where the real system binaries sit: the Windows
// directory itself, or Microsoft's ProgramData. Anchored on the actual system
// directory rather than on the word "windows", because that word is part of a
// path anyone can choose.
bool PathUnderSystemDirs(const std::string& lowerPath) {
  static const std::string win = [] {
    wchar_t buf[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(buf, MAX_PATH);
    return n ? Lower(Narrow(std::wstring(buf, n))) : std::string("c:\\windows");
  }();
  if (lowerPath.size() >= win.size() && lowerPath.compare(0, win.size(), win) == 0 &&
      (lowerPath.size() == win.size() || lowerPath[win.size()] == '\\'))
    return true;
  return lowerPath.find("\\programdata\\microsoft\\") != std::string::npos;
}

// A window on screen, whatever state it is in: minimised still counts, because
// he opened the program and the tray is where it went.
BOOL CALLBACK CollectVisiblePids(HWND h, LPARAM lp) {
  auto* out = reinterpret_cast<std::unordered_set<uint32_t>*>(lp);
  if (out && IsWindowVisible(h)) {
    RECT r{};
    if (GetWindowRect(h, &r) && r.right > r.left && r.bottom > r.top) {
      DWORD pid = 0;
      GetWindowThreadProcessId(h, &pid);
      if (pid) out->insert((uint32_t)pid);
    }
  }
  return TRUE;
}
}  // namespace

// The packets held for their window go back through the same decision they were
// held for: by now the socket event has usually landed, so the program is named
// and the verdict is real. A flow that never names itself is let through and
// counted, because a machine with no resolver is worse than a flow we cannot
// attribute.
void Engine::drainGrace() {
  if (!chokeOn_.load(std::memory_order_relaxed)) {
    std::deque<GracePkt> out;
    {
      std::lock_guard<std::mutex> g(graceMu_);
      out.swap(graceQ_);
    }
    // The mode went off while these were held: they go back through the whole
    // decision rather than straight out, so a quota or a rule still applies to
    // them.
    for (auto& pk : out) handlePacket(pk.data.data(), (unsigned)pk.data.size(), pk.addr);
    return;
  }
  const uint64_t nowMs = GetTickCount64();
  std::deque<GracePkt> due;
  {
    std::lock_guard<std::mutex> g(graceMu_);
    while (!graceQ_.empty() && graceQ_.front().due <= nowMs) {
      due.push_back(std::move(graceQ_.front()));
      graceQ_.pop_front();
    }
  }
  for (auto& pk : due) handlePacket(pk.data.data(), (unsigned)pk.data.size(), pk.addr);
}

void Engine::applyPolicy(Proc& p, const Policy& pol, bool pingActive) {
  bool game = pol.games.count(p.name) > 0;
  p.isGame = game;
  bool allowlisted = pol.allow.count(p.name) > 0 ||
                     (!pol.engagedGame.empty() && p.name == pol.engagedGame) || p.name == "flowlock.exe";
  p.allowed = allowlisted;
  auto it = pol.rules.find(p.name);
  Rule r;
  if (it != pol.rules.end()) r = it->second;
  // The floor the shaping layer actually holds. A config written by hand (or by
  // an older build) can ask for less; enforcing the floor beats passing the
  // traffic at full speed while the row says it is capped.
  auto floorKB = [](int kb) { return kb > 0 && kb < 200 ? 200 : kb; };
  uint64_t down = (uint64_t)std::max(0, floorKB(r.downKB)) * 1024ull;
  uint64_t up = (uint64_t)std::max(0, floorKB(r.upKB)) * 1024ull;
  // An explicit per-app block never applies to an essential process: the apps
  // table hides those rows and offers no toggle, and this is the second lock.
  // What game mode and panic mute may never cut: essential Windows and
  // security processes, the game's anti-cheat and platform companions, system
  // paths, and anything we cannot identify. Anti-cheat drivers (Riot
  // Vanguard) protect the game's own process, so its name reads "unknown"
  // and its path is empty; cutting the unidentified cuts the game itself,
  // which is what took the whole machine offline for the user.
  std::string lp = Lower(p.path);
  // The same anchored test the choke floor uses: the word "windows" in a path
  // is not proof of anything, but the real system directory is.
  bool protectedProc = IsEssentialName(p.name) || IsGameCompanion(p.name) ||
                       IsTunnelProcess(p.name) || p.name == "unknown" || p.path.empty() ||
                       PathUnderSystemDirs(lp);
  // neverNarrow: the processes whose local ports stay out of the intercept
  // filter entirely (driver fast path), not just out of enforcement.
  p.neverNarrow = game || allowlisted || protectedProc;
  bool blocked = (r.block && !IsEssentialName(p.name) && !IsTunnelProcess(p.name)) ||
                 (panic_ && !game && !protectedProc);
  bool throttled = false;
  auto minNZ = [](uint64_t a, uint64_t b) { return a == 0 ? b : std::min(a, b); };
  uint64_t bg = std::max<uint64_t>(pol.bgBytes, 1024);
  // Game mode: only the allowed apps and the running game keep the network.
  // Nothing here happens until the user pressed the button.
  // Fail safe: game mode never narrows a process that is itself in the games
  // list. Detection can latch onto a launcher or bootstrapper (VALORANT.exe
  // next to valorant-win64-shipping.exe); if engagement names the wrong one,
  // the real game must still keep its network.
  if (pol.engaged && !allowlisted && !protectedProc && !game) {
    if (pol.strictCut) {
      blocked = true;
    } else {
      down = minNZ(down, bg);
      up = minNZ(up, bg);
      throttled = true;
    }
  }
  if (pingActive && pol.pingGuard && !allowlisted && !blocked && !protectedProc && !game) {
    // Only an app that is actually sending can be the cause of a queue on the
    // line, so only that app is slowed. A quiet app is left alone instead of
    // being dragged through the intercept for nothing.
    if (p.upBps + p.downBps > (double)bg) {
      down = minNZ(down, bg);
      up = minNZ(up, bg);
      throttled = true;
    }
  }
  // A reached quota. Never applies to the game, the allowed apps, FlowLock
  // itself or anything protected, so a machine-wide quota cannot take the
  // whole machine offline.
  if (!protectedProc && !game && !allowlisted) {
    if (p.quotaBlock.load(std::memory_order_relaxed)) blocked = true;
    uint64_t qt = p.quotaThrottle.load(std::memory_order_relaxed);
    if (qt > 0 && !blocked) {
      down = minNZ(down, qt);
      up = minNZ(up, qt);
      throttled = true;
    }
  }
  if (pol.prioOn && !blocked && !protectedProc && !game && !allowlisted) {
    uint64_t pd = p.prioDown.load(std::memory_order_relaxed), pu = p.prioUp.load(std::memory_order_relaxed);
    if (pd > 0) { down = minNZ(down, pd); throttled = true; }
    if (pu > 0) { up = minNZ(up, pu); throttled = true; }
  }
  // Save Mode: everything that can be limited is held to one low rate, except
  // the program the user is working in. It never blocks anything and never
  // touches the processes that keep the machine's networking and updates alive:
  // the decision is the same function the self-test puts a synthetic table
  // through, so what ships and what is tested cannot drift apart.
  p.saver = saver::Untouched;
  if (pol.saverOn) {
    saver::Facts f;
    f.essential = IsEssentialName(p.name);
    f.companion = IsGameCompanion(p.name);
    f.tunnel = IsTunnelProcess(p.name);
    f.self = (p.name == "flowlock.exe");
    f.unidentified = (p.name == "unknown");
    f.pathEmpty = p.path.empty();
    f.pathUnderWindows = lp.find("\\windows\\") != std::string::npos ||
                         lp.find("\\programdata\\microsoft\\") != std::string::npos;
    const std::string exempt = pol.saverApp.empty() ? pol.saverFg : pol.saverApp;
    f.inFront = !exempt.empty() && p.name == exempt;
    f.keep = pol.saverKeep.count(p.name) > 0;
    p.saver = saver::Decide(f);
    if (p.saver == saver::HeldBack) {
      down = minNZ(down, pol.saverSlowBytes);
      up = minNZ(up, pol.saverSlowBytes);
      throttled = true;
    } else if (p.saver == saver::FullSpeed) {
      // High is the line's own rate, so it adds no cap of ours.
      const uint64_t lv = saver::LevelBytes(pol.saverLevel, (uint64_t)lineDown_, pol.saverSlowBytes);
      if (lv > 0) {
        down = minNZ(down, lv);
        up = minNZ(up, lv);
        throttled = true;
      }
    }
  }
  // Choke: the same process table, a harder decision. The floor is the list
  // Save Mode already never touches, and it comes first: a choke that can take
  // out the resolver, the tunnel or the security products is not a choke, it is
  // a machine with no network.
  int chokeNow = 0;
  if (pol.saverOn && pol.saverMode == 1) {
    saver::ChokeFacts cf;
    // A name is not a floor on its own: any binary can call itself svchost.exe.
    // The system names only count from where the real ones live, and an image
    // we could not read at all stays in the floor because guessing about it is
    // how a machine loses its resolver. The anti-cheat, the tunnel and FlowLock
    // itself are matched by name on purpose - they have to keep working even
    // from an install path he chose.
    const bool systemPath = p.path.empty() || PathUnderSystemDirs(lp);
    cf.floor = (IsEssentialName(p.name) && systemPath) || IsGameCompanion(p.name) ||
               IsTunnelProcess(p.name) || (p.name == "flowlock.exe") || (p.name == "unknown") || systemPath;
    const std::string chExempt = pol.saverApp.empty() ? pol.saverFg : pol.saverApp;
    cf.inFront = !chExempt.empty() && p.name == chExempt;
    // A program that was on screen in the last ten minutes keeps its network
    // even after it puts its window away. Without this, a chat client that
    // closes to the tray went silent the moment he closed it, with the screen
    // still saying the mode was on and nothing saying why.
    cf.visible = pol.chokeVisiblePids.count(p.pid) > 0 || pol.chokeRecentNames.count(p.name) > 0;
    cf.keep = pol.chokeKeep.count(p.name) > 0;
    chokeNow = saver::ChokeDecide(cf) == saver::ChokeAllow ? 1 : 2;
  }
  p.choke.store(chokeNow, std::memory_order_relaxed);
  p.throttled = throttled;
  p.limDown = down;
  p.limUp = up;
  p.blocked = blocked;
}

std::vector<quota::Status> Engine::quotaStatus() {
  std::lock_guard<std::mutex> lk(quotaMu_);
  return quota_.status();
}

std::vector<quota::Event> Engine::takeQuotaEvents() {
  std::lock_guard<std::mutex> lk(quotaMu_);
  std::vector<quota::Event> out;
  out.swap(quotaEvents_);
  return out;
}

void Engine::resetQuota(const std::string& id) {
  std::lock_guard<std::mutex> lk(quotaMu_);
  quota_.reset(id);
}

void Engine::updateStats(const std::vector<std::pair<std::string, std::pair<uint64_t, uint64_t>>>& deltas) {
  if (deltas.empty()) return;
  SYSTEMTIME st;
  GetLocalTime(&st);
  int64_t day = stats::DayNumber(st.wYear, st.wMonth, st.wDay);
  std::lock_guard<std::mutex> lk(statsMu_);
  for (auto& d : deltas) statsHist_.add(d.first, day, d.second.first, d.second.second);
  if (day != lastStatsDay_) {
    lastStatsDay_ = day;
    statsHist_.prune(day, 90);  // weeks of history, not a lifetime of it
  }
}

// One line per connection decision, written only when a connection is first
// seen or when what happens to it changes, so the log stays readable.
void Engine::logDecisions(const std::vector<std::shared_ptr<Proc>>& list, const Policy& pol) {
  std::unordered_map<uint32_t, std::shared_ptr<Proc>> byPid;
  for (auto& p : list) byPid[p->pid] = p;
  std::unordered_map<uint64_t, FlowEntry> flows;
  {
    std::lock_guard<std::mutex> lk(flowMu_);
    flows = flows_;
  }
  if (flows.empty()) return;
  std::vector<stats::Entry> fresh;
  for (auto& f : flows) {
    auto pit = byPid.find(f.second.pid);
    if (pit == byPid.end()) continue;
    Proc& p = *pit->second;
    if (p.name == "flowlock.exe" || p.name == "unknown") continue;
    stats::Verdict v = stats::Verdict::Allowed;
    std::string rule;
    if (p.blocked.load()) {
      if (p.quotaBlock.load()) {
        v = stats::Verdict::QuotaBlocked;
        rule = "quota";
      } else if (panic_) {
        v = stats::Verdict::Panic;
        rule = "panic mute";
      } else if (pol.engaged && !p.allowed && !p.isGame) {
        v = stats::Verdict::GameMode;
        rule = "game mode";
      } else {
        v = stats::Verdict::Blocked;
        rule = "rule:" + p.name;
      }
    } else if (p.quotaThrottle.load() > 0) {
      v = stats::Verdict::Limited;
      rule = "quota throttle";
    } else if (p.prioDown.load() > 0 || p.prioUp.load() > 0) {
      v = stats::Verdict::Limited;
      rule = "priority";
    } else if (p.limDown.load() > 0 || p.limUp.load() > 0) {
      v = stats::Verdict::Limited;
      rule = "rule:" + p.name;
    }
    if (v == stats::Verdict::Allowed) continue;  // the log is about decisions, not everything
    std::string tag = std::string(stats::VerdictName(v)) + "|" + rule;
    auto it = loggedFlows_.find(f.first);
    if (it != loggedFlows_.end() && it->second == tag) continue;
    loggedFlows_[f.first] = tag;
    stats::Entry e;
    e.ts = (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
               .count();
    e.app = p.name;
    size_t slot = (size_t)((f.first * 11400714819323198485ull) >> 52) & (kRemoteSlots - 1);
    if (remoteKeys_[slot].load(std::memory_order_acquire) == f.first)
      e.remote = connlimit::ToText(remoteAddrs_[slot].load(std::memory_order_relaxed));
    e.remotePort = (uint16_t)(f.first & 0xffff);
    e.proto = (uint8_t)(f.first >> 32);
    e.verdict = v;
    e.rule = rule;
    fresh.push_back(e);
  }
  if (loggedFlows_.size() > 4096) loggedFlows_.clear();
  if (fresh.empty()) return;
  std::lock_guard<std::mutex> lk(statsMu_);
  for (auto& e : fresh) connLogBuf_ += stats::FormatEntry(e);
}

void Engine::flushStats() {
  std::string histText, logText;
  {
    std::lock_guard<std::mutex> lk(statsMu_);
    histText = statsHist_.save();
    logText.swap(connLogBuf_);
  }
  std::error_code ec;
  {
    std::ofstream f(FlowLockDataDir() / L"stats.txt", std::ios::trunc);
    if (f) f << histText;
  }
  if (!logText.empty()) {
    auto path = FlowLockDataDir() / connLogPath().c_str();
    // The line count is kept in memory: reading the whole log back on every
    // flush is what made a 30 second flush cost more as the log grew.
    const std::string today = connLogPath();
    if (logPath_ != today) {
      logPath_ = today;
      logLines_ = 0;
      std::ifstream in(path, std::ios::binary);
      if (in) {
        std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        for (char ch : s)
          if (ch == '\n') logLines_++;
      }
    }
    for (char ch : logText)
      if (ch == '\n') logLines_++;
    if (logLines_ > 20000) {
      // Only rewrite the file when it has actually outgrown its cap: appending
      // is one small write, rewriting the whole file is not.
      std::string existing;
      {
        std::ifstream in(path, std::ios::binary);
        if (in) existing.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      }
      existing += logText;
      existing = stats::TrimLog(existing, 20000);
      std::ofstream out(path, std::ios::trunc);
      if (out) out << existing;
      logLines_ = 0;
      for (char ch : existing)
        if (ch == '\n') logLines_++;
    } else {
      std::ofstream out(path, std::ios::app);
      if (out) out << logText;
    }
  }
}

std::string Engine::connLogPath() {
  SYSTEMTIME st;
  GetLocalTime(&st);
  char buf[32];
  snprintf(buf, sizeof(buf), "conn-log-%04d%02d%02d.txt", st.wYear, st.wMonth, st.wDay);
  return buf;
}

std::vector<stats::Day> Engine::appHistory(const std::string& app) {
  std::lock_guard<std::mutex> lk(statsMu_);
  return statsHist_.app(app);
}

std::vector<std::string> Engine::historyApps() {
  std::lock_guard<std::mutex> lk(statsMu_);
  return statsHist_.apps();
}

std::string Engine::exportHistoryCsv() {
  std::lock_guard<std::mutex> lk(statsMu_);
  return statsHist_.csv();
}

std::vector<stats::Entry> Engine::recentConnections(size_t max) {
  std::vector<stats::Entry> out;
  if (max == 0) return out;
  std::ifstream in(FlowLockDataDir() / connLogPath().c_str(), std::ios::binary);
  if (!in) return out;
  // The log grows all day and the window asks for its newest rows every couple
  // of seconds. Reading the whole file to keep the tail made that call slower
  // the longer the machine stayed on, so only the tail is read: blocks backwards
  // until enough whole lines are in hand, then the last `max` of them.
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (size <= 0) return out;
  const size_t wantLines = max + 1;
  std::string tail;
  std::streamoff pos = size;
  size_t newlines = 0;
  while (pos > 0 && newlines < wantLines) {
    const std::streamoff step = std::min<std::streamoff>(16384, pos);
    pos -= step;
    std::string chunk((size_t)step, '\0');
    in.seekg(pos, std::ios::beg);
    in.read(&chunk[0], step);
    chunk.resize((size_t)in.gcount());
    newlines += (size_t)std::count(chunk.begin(), chunk.end(), '\n');
    tail.insert(0, chunk);
  }
  // The first line of the tail is usually a fragment of a line cut by the block
  // boundary; ParseEntry refuses it and it is skipped.
  std::vector<std::string> lines;
  size_t start = 0;
  for (;;) {
    const size_t nl = tail.find('\n', start);
    if (nl == std::string::npos) {
      if (start < tail.size()) lines.push_back(tail.substr(start));
      break;
    }
    lines.push_back(tail.substr(start, nl - start));
    start = nl + 1;
  }
  for (size_t i = lines.size(); i > 0 && out.size() < max; i--) {
    stats::Entry e;
    if (stats::ParseEntry(lines[i - 1], &e)) out.push_back(e);
  }
  return out;
}

size_t Engine::connTracked() {
  std::lock_guard<std::mutex> lk(connMu_);
  return connBuckets_.size();
}

void Engine::saveQuotaUsage() {
  std::string text;
  {
    std::lock_guard<std::mutex> lk(quotaMu_);
    text = quota_.save();
  }
  std::error_code ec;
  auto path = FlowLockDataDir() / L"quota-usage.txt";
  auto tmp = FlowLockDataDir() / L"quota-usage.tmp";
  {
    std::ofstream f(tmp, std::ios::trunc);
    if (!f) return;
    f << text;
  }
  std::filesystem::rename(tmp, path, ec);
}

// Once per control tick: configure the tracker from the settings, roll periods,
// raise events, and tell each process whether a reached quota covers it.
void Engine::updateQuotas(const std::vector<std::shared_ptr<Proc>>& list, const Policy& pol, bool pingActive,
                          double) {
  std::vector<quota::Def> defs;
  {
    std::lock_guard<std::mutex> lk(cfg_.m);
    defs = cfg_.quotas;
  }
  SYSTEMTIME st;
  GetLocalTime(&st);
  static bool statsLoaded = false;
  if (!statsLoaded) {
    statsLoaded = true;
    std::ifstream f(FlowLockDataDir() / L"stats.txt");
    if (f) {
      std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      std::lock_guard<std::mutex> lk(statsMu_);
      statsHist_.load(text);
    }
  }
  quota::LocalTime lt;
  lt.year = st.wYear; lt.month = st.wMonth; lt.day = st.wDay; lt.hour = st.wHour; lt.minute = st.wMinute;
  bool changed = false;
  {
    std::lock_guard<std::mutex> lk(quotaMu_);
    if (!quotaLoaded_) {
      quotaLoaded_ = true;
      std::ifstream f(FlowLockDataDir() / L"quota-usage.txt");
      if (f) {
        std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        quota_.load(text);
      }
    }
    quota_.configure(defs);
    for (auto& e : quota_.tick(lt)) quotaEvents_.push_back(e);
    for (int b = 0; b < 3; b++) {
      mqb_[b].room = quota_.blockRoom("*", b);
      mqb_[b].spent = 0;
    }
    if (quotaEvents_.size() > 64) quotaEvents_.erase(quotaEvents_.begin(), quotaEvents_.end() - 64);
    for (auto& p : list) {
      for (int bi = 0; bi < 3; bi++) {
        p->qb[bi].room = p->name == "unknown" ? -1 : quota_.blockRoom(p->name, bi);
        p->qb[bi].spent = 0;
      }
      bool b = quota_.blocked(p->name);
      uint64_t t = quota_.throttleBps(p->name);
      if (p->quotaBlock.load() != b || p->quotaThrottle.load() != t) {
        p->quotaBlock = b;
        p->quotaThrottle = t;
        changed = true;
      }
    }
  }
  if (changed)
    for (auto& p : list) applyPolicy(*p, pol, pingActive);
  auto now = Clock::now();
  if (std::chrono::duration<double>(now - lastQuotaSave_).count() > 30.0) {
    lastQuotaSave_ = now;
    if (!defs.empty()) saveQuotaUsage();
  }
}

int Engine::prioLevelOf(const std::string& exe) {
  std::shared_ptr<const Policy> pol;
  {
    std::lock_guard<std::mutex> lk(polMu_);
    pol = policy_;
  }
  if (!pol) return prio::Normal;
  if (pol->games.count(exe) && !IsLauncherName(exe)) return prio::Critical;
  auto it = pol->prio.find(exe);
  return it != pol->prio.end() ? std::clamp(it->second, 0, 3) : (int)prio::Normal;
}

bool Engine::measureLineNow() {
  // Asked by the user: the attempt counter starts again.
  measureFails_ = 0;
  if (measuring_.exchange(true)) return false;
  // Two threads can ask at once (the window and the service pipe), and moving or
  // joining a running thread outside a lock is undefined behaviour.
  std::lock_guard<std::mutex> lk(measureMu_);
  if (measureThread_.joinable()) measureThread_.join();
  lastMeasure_ = Clock::now();
  std::string host;
  {
    std::lock_guard<std::mutex> lk2(cfg_.m);
    host = cfg_.lineTestHost;
  }
  if (host.empty()) host = "speed.cloudflare.com";
  // A new run starts from nothing: the previous numbers belong to the previous
  // run and must not sit on screen while this one is still measuring.
  ltDown_ = 0;
  ltUp_ = 0;
  ltAt_ = 0;
  ltFail_ = 0;
  ltPhase_ = 1;
  measureThread_ = std::thread([this, host]() {
    // The live rates go straight into the numbers the page draws, so the needle
    // climbs with the run; the final average replaces them when it lands.
    linebw::Result r = linebw::Measure(6, &running_, host, &ltPhase_, &ltDown_, &ltUp_);
    if (r.ok && running_) {
      setLineMeasured(r.downBps, r.upBps);
      ltDown_ = r.downBps;
      ltUp_ = r.upBps;
      ltAt_ = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
      ltPhase_ = 3;
    } else if (running_) {
      measureFails_++;  // no number: wait longer before spending more data
      ltFail_ = 1;
      ltPhase_ = 4;
    } else {
      ltPhase_ = 0;  // stopped because the app is closing: no result to show
    }
    measuring_ = false;
  });
  return true;
}

LineTestInfo Engine::lineTest() const {
  LineTestInfo li;
  li.phase = ltPhase_.load();
  li.downBps = ltDown_.load();
  li.upBps = ltUp_.load();
  li.atUnix = ltAt_.load();
  li.failCode = ltFail_.load();
  return li;
}

std::string Engine::lineTestHost() {
  std::lock_guard<std::mutex> lk(cfg_.m);
  return cfg_.lineTestHost.empty() ? std::string("speed.cloudflare.com") : cfg_.lineTestHost;
}

// A measurement is the best evidence there is, so it replaces the stored value
// (a line can get slower as well as faster). Passive learning only raises it.
void Engine::setLineMeasured(double d, double u) {
  if (d > 0) {
    learnedDown_ = d;
    measuredDown_ = d;
  }
  if (u > 0) {
    learnedUp_ = u;
    measuredUp_ = u;
  }
  if (d > 0 || u > 0) {
    std::lock_guard<std::mutex> lk(cfg_.m);
    cfg_.autoDownKB = (int)(learnedDown_.load() / 1024.0);
    cfg_.autoUpKB = (int)(learnedUp_.load() / 1024.0);
    cfg_.dirty = true;
  }
}

// Runs once per control tick after the speeds are fresh: learns the line's
// capacity, asks the scheduler who must wait, and applies the answer.
void Engine::updatePriorities(const std::vector<std::shared_ptr<Proc>>& list, const Policy& pol,
                              bool pingActive) {
  auto now = Clock::now();
  // Capacity: typed in wins; otherwise the best the app has seen or measured.
  // The passive part only ever raises it: a quiet evening must not shrink it.
  double manualD = 0, manualU = 0;
  {
    std::lock_guard<std::mutex> lk(cfg_.m);
    manualD = (double)cfg_.lineDownKB * 1024.0;
    manualU = (double)cfg_.lineUpKB * 1024.0;
    if (learnedDown_ == 0 && cfg_.autoDownKB > 0) learnedDown_ = (double)cfg_.autoDownKB * 1024.0;
    if (learnedUp_ == 0 && cfg_.autoUpKB > 0) learnedUp_ = (double)cfg_.autoUpKB * 1024.0;
  }
  idleNow_ = totDown_.load() < 32.0 * 1024 && totUp_.load() < 32.0 * 1024;
  // With no capacity known, or a stale one, measure it while the line is idle:
  // first run, and again after a day. Never while a game is engaged.
  // A mode on means the app itself must not be spending the line: an automatic
  // measurement is real data, so it waits until the mode is off. The button and
  // the speed test stay, because those are his own decisions.
  if (pol.prioOn && !pol.saverOn && manualD <= 0 && manualU <= 0 && idleNow_ && !engaged_ && !measuring_ &&
      !pingActive) {
    // A measurement is real data spent on the user's line, so a line that keeps
    // refusing to give a number is not asked again every two minutes forever:
    // each failure doubles the wait (2, 4, 8, 16 minutes) and after five tries
    // the app stops asking until he asks himself.
    bool never = lastMeasure_.time_since_epoch().count() == 0;
    bool unknown = learnedDown_ == 0 || learnedUp_ == 0;
    double since = never ? 1e9 : std::chrono::duration<double>(now - lastMeasure_).count();
    const double wait = measureFails_ == 0 ? 120.0 : std::min(1800.0, 120.0 * std::pow(2.0, (double)measureFails_));
    if (never) {
      if (measureFails_ < 5) measureLineNow();
    } else if (unknown && measureFails_ < 5 && since > wait) {
      measureLineNow();
    } else if (since > 86400.0) {
      measureLineNow();
    }
  }
  avgDown_ = avgDown_ * 0.8 + totDown_.load() * 0.2;
  avgUp_ = avgUp_ * 0.8 + totUp_.load() * 0.2;
  // Only trust a peak that was reached with nothing slowed by us.
  bool slowed = false;
  for (auto& p : list)
    if (p->limDown.load() > 0 || p->limUp.load() > 0) { slowed = true; break; }
  if (!slowed) {
    if (avgDown_ > learnedDown_) learnedDown_ = avgDown_;
    if (avgUp_ > learnedUp_) learnedUp_ = avgUp_;
  }
  // A passive peak only ever rose, which lets one ISP burst inflate the
  // estimate for good and switch shaping off. It now fades 2% a day toward the
  // last real measurement and can never sit more than 10% above it.
  double dtSec = std::max(0.05, std::chrono::duration<double>(now - lastLineDecay_).count());
  lastLineDecay_ = now;
  if (measuredDown_ > 0 || measuredUp_ > 0) {
    if (measuredDown_ > 0) {
      double d = learnedDown_.load() * (1.0 - 0.02 * std::min(dtSec, 3600.0) / 86400.0);
      learnedDown_ = std::min(d, measuredDown_ * 1.10);
    }
    if (measuredUp_ > 0) {
      double u = learnedUp_.load() * (1.0 - 0.02 * std::min(dtSec, 3600.0) / 86400.0);
      learnedUp_ = std::min(u, measuredUp_ * 1.10);
    }
  }
  lineDown_ = manualD > 0 ? manualD : learnedDown_.load();
  lineUp_ = manualU > 0 ? manualU : learnedUp_.load();
  if (std::chrono::duration<double>(now - lastSaveLine_).count() > 60.0) {
    lastSaveLine_ = now;
    std::lock_guard<std::mutex> lk(cfg_.m);
    int d = (int)(learnedDown_.load() / 1024.0), u = (int)(learnedUp_.load() / 1024.0);
    if (d != cfg_.autoDownKB || u != cfg_.autoUpKB) {
      cfg_.autoDownKB = d;
      cfg_.autoUpKB = u;
      cfg_.dirty = true;
    }
  }

  std::vector<prio::App> apps;
  std::vector<std::shared_ptr<Proc>> byIdx;
  if (pol.prioOn) {
    for (auto& p : list) {
      prio::App a;
      a.id = p->pid;
      if (p->isGame && !IsLauncherName(p->name)) {
        a.level = prio::Critical;
      } else {
        auto it = pol.prio.find(p->name);
        a.level = it != pol.prio.end() ? std::clamp(it->second, 0, 3) : (int)prio::Normal;
      }
      p->level = a.level;
      a.eligible = !p->neverNarrow.load() && !p->blocked.load();
      a.down = p->downBps;
      a.up = p->upBps;
      a.idleSec = std::chrono::duration<double>(now - p->lastActive).count();
      apps.push_back(a);
      byIdx.push_back(p);
    }
  }
  std::unordered_map<uint32_t, prio::Caps> caps;
  if (pol.prioOn) {
    double t = std::chrono::duration<double>(now.time_since_epoch()).count();
    caps = sched_.update(t, lineDown_, lineUp_, apps);
  } else {
    sched_.reset();
  }
  prioClamp_ = pol.prioOn && (sched_.clampOn(0) || sched_.clampOn(1));
  bool changed = false;
  for (auto& p : list) {
    auto it = caps.find(p->pid);
    uint64_t d = it != caps.end() ? it->second.down : 0, u = it != caps.end() ? it->second.up : 0;
    if (p->prioDown.load() != d || p->prioUp.load() != u) {
      p->prioDown = d;
      p->prioUp = u;
      changed = true;
    }
  }
  if (changed)
    for (auto& p : list) applyPolicy(*p, pol, pingActive);
}

void Engine::controlLoop() {
  st("thread: controlLoop");
  auto lastFallback = Clock::now();
  auto lastSensors = Clock::now();
  bool sensorsStarted = false;
  auto lastWantFrames = Clock::now() - std::chrono::seconds(60);
  auto lastTick = Clock::now();
  while (running_) {
    for (int i = 0; i < 5 && running_; i++) {
      if (dirtyTick_.exchange(false)) break;  // a process was just identified
      Sleep(100);
    }
    if (!running_) break;
    auto now = Clock::now();
    double dt = std::max(0.05, std::chrono::duration<double>(now - lastTick).count());
    lastTick = now;

    // Choke's exempt set follows what he opens, so it is re-read on a short
    // interval while the mode is on, and not at all when it is off. The scan is
    // EnumWindows plus a rectangle test: no COM, no cross-process reads, about a
    // millisecond a pass, which is why it can run every two seconds.
    bool chokeWanted = false;
    {
      std::lock_guard<std::mutex> lk(cfg_.m);
      chokeWanted = cfg_.saverOn && cfg_.saverMode == 1;
    }
    if (lastVisibleScan_.time_since_epoch().count() == 0) lastVisibleScan_ = now - std::chrono::seconds(60);
    if (chokeWanted && std::chrono::duration<double>(now - lastVisibleScan_).count() >= 2.0) {
      visiblePids_.clear();
      EnumWindows(CollectVisiblePids, (LPARAM)&visiblePids_);
      lastVisibleScan_ = now;
      // Remember which programs these are, not just their pids: the pid of a
      // program that closed to the tray is the same pid, but the window is
      // gone, and the name is what the choke decides on.
      {
        std::lock_guard<std::mutex> dl(detMu_);
        for (uint32_t vp : visiblePids_) {
          auto it = detPidName_.find(vp);
          if (it != detPidName_.end() && !it->second.empty()) seenOnScreen_[it->second] = now;
        }
      }
      for (auto it = seenOnScreen_.begin(); it != seenOnScreen_.end();) {
        if (std::chrono::duration<double>(now - it->second).count() > 1800.0) it = seenOnScreen_.erase(it);
        else ++it;
      }
    }
    auto pol = std::make_shared<Policy>();
    int saverSlowNow = 0;
    {
      std::lock_guard<std::mutex> lk(cfg_.m);
      for (auto& kv : cfg_.rules) pol->rules[kv.first] = kv.second;
      for (auto& g : cfg_.games) pol->games.insert(g);
      pol->gameExclude = cfg_.gameExclude;
      for (auto& a : cfg_.allow) pol->allow.insert(a);
      pol->gameMode = cfg_.gameMode;
      pol->strictCut = cfg_.strictCut && !autoEngaged_;
      {
        std::lock_guard<std::mutex> dl(detMu_);
        pol->engagedGame = engagedGame_;
      }
      // Fail safe: engaged with no identified game narrows nothing.
      pol->engaged = engaged_ && !pol->engagedGame.empty();
      pol->pingGuard = cfg_.pingGuard;
      pol->prioOn = cfg_.prioOn;
      pol->conn = cfg_.connRules;
      for (auto& kv : cfg_.prio) pol->prio[kv.first] = kv.second;
      pol->bgBytes = (uint64_t)std::max(1, cfg_.bgLimitKB) * 1024ull;
      pol->pingTarget = cfg_.pingTarget;
      pol->threshold = cfg_.pingThreshold;
      pol->saverOn = cfg_.saverOn;
      saverSlowNow = cfg_.saverSlowKB;
      pol->saverSlowBytes = (uint64_t)std::max(8, cfg_.saverSlowKB) * 1024ull;
      pol->saverLevel = std::clamp(cfg_.saverLevel, 0, 2);
      pol->saverApp = cfg_.saverApp;
      for (auto& k : cfg_.saverKeep) pol->saverKeep.insert(k);
      pol->saverMode = cfg_.saverMode == 1 ? 1 : 0;
      for (auto& k : cfg_.chokeKeep) pol->chokeKeep.insert(k);
      if (chokeWanted) {
        pol->chokeVisiblePids = visiblePids_;
        for (const auto& kv : seenOnScreen_)
          if (std::chrono::duration<double>(now - kv.second).count() < 600.0)
            pol->chokeRecentNames.insert(kv.first);
      }
      // The program in front, for Save Mode's exemption. The pid map is the
      // detection snapshot's, refreshed when the foreground changes and every
      // five seconds; when it has no answer the page says nothing is exempt
      // rather than the app quietly exempting the wrong thing.
      if (cfg_.saverOn) {
        HWND fg = GetForegroundWindow();
        if (fg) {
          DWORD fpid = 0;
          GetWindowThreadProcessId(fg, &fpid);
          std::lock_guard<std::mutex> dl(detMu_);
          auto it = detPidName_.find(fpid);
          if (it != detPidName_.end()) pol->saverFg = it->second;
        }
      }
    }
    {
      std::lock_guard<std::mutex> sl(saverMu_);
      saverFg_ = pol->saverFg;
    }
    // The Windows Update half follows the switch: applied while it is on, put
    // back to exactly what was there when it goes off.
    syncSaverDo(pol->saverOn, saverSlowNow);
    {
      std::lock_guard<std::mutex> lk(polMu_);
      policy_ = pol;
    }
    // Published after the policy it belongs to: a packet that sees the mode on
    // also sees the verdicts that go with it, and one that sees it off sees a
    // policy that is already off.
    const bool chokeNow = pol->saverOn && pol->saverMode == 1;
    if (chokeNow && !chokeOn_.load(std::memory_order_relaxed)) chokeGrace_.ResetCounters();
    chokeOn_.store(chokeNow);

    // Detection: what is running, and what the user has in front. This never
    // changes the network; it only decides whether the game-mode button shows.
    const uint32_t fgSerial = g_fgSerial.load(std::memory_order_relaxed);
    const bool fgChanged = fgSerial != lastFgSerial_;
    lastFgSerial_ = fgSerial;
    // A full snapshot is not free, and it was taken every cycle. It is taken
    // when the window in front changed (the hook says so at that instant), when
    // there is no list yet, or every five seconds as a safety net for anything
    // that changes without a foreground event.
    const bool dueSnap =
        fgChanged || detPidName_.empty() || std::chrono::duration<double>(now - lastSnap_).count() > 5.0;
    if (dueSnap) {
      detAlive_.clear();
      detRunning_.clear();
      detPidName_.clear();
      detGame_.clear();
      launcher_ = false;
      lastSnap_ = now;
    }
    std::unordered_set<uint32_t>& alive = detAlive_;
    std::unordered_set<std::string>& running = detRunning_;
    std::unordered_map<uint32_t, std::string>& pidName = detPidName_;
    std::string det;
    // The process that owns the game window, when one is known. This is what the
    // frame counter measures, so it has to be recorded on every detection path.
    uint32_t detPid = 0;
    // A fullscreen app that is not a browser, a player, a launcher or a desktop
    // drawer: the only kind of process whose presents are allowed to say "this is
    // a game". The frame-event session has to be running for that question to be
    // answerable, which is why the caller starts it for a candidate too.
    bool candidate = false;
    HANDLE snap = dueSnap ? CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) : INVALID_HANDLE_VALUE;
    if (snap != INVALID_HANDLE_VALUE) {
      PROCESSENTRY32W pe;
      pe.dwSize = sizeof(pe);
      if (Process32FirstW(snap, &pe)) {
        do {
          std::string n = Lower(Narrow(pe.szExeFile));
          alive.insert(pe.th32ProcessID);
          running.insert(n);
          pidName[pe.th32ProcessID] = n;
          // A launcher is never the game: if one slipped into the games list,
          // it must not win detection (engaging it would cut the real game).
          // Cached, not local: a cycle that skips the snapshot must still see the
          // game and the launcher the last one found, or detection would flap.
          if (pol->games.count(n) && !IsLauncherName(n)) {
            if (detGame_.empty()) detGame_ = n;
            // Prefer a known game exe over a bootstrapper: VALORANT.exe runs
            // next to valorant-win64-shipping.exe, and engaging the
            // bootstrapper leaves the real game unnamed by the session.
            if (IsSignalExe(n) && !IsSignalExe(detGame_)) detGame_ = n;
          }
          if (!launcher_) {
            for (const char* l : kLaunchers)
              if (n == l) { launcher_ = true; break; }
          }
        } while (Process32NextW(snap, &pe));
      }
      CloseHandle(snap);
    }
    det = detGame_;
    bool launcher = launcher_;
    // the window in front is the strongest signal: prefer it over a background process
    bool detFg = false;
    HWND fg = GetForegroundWindow();
    if (fg) {
      DWORD fpid = 0;
      GetWindowThreadProcessId(fg, &fpid);
      auto it = pidName.find(fpid);
      if (it != pidName.end() && pol->games.count(it->second)) {
        det = it->second;
        detFg = true;
        detPid = fpid;
      } else {
        wchar_t wt[512];
        int wn = GetWindowTextW(fg, wt, 512);
        if (wn > 0) {
          std::string title = Lower(Narrow(std::wstring(wt, wn)));
          for (const auto& sig : kSignals) {
            if (title.find(sig.title) == std::string::npos) continue;
            if (!running.count(sig.exe)) continue;
            det = sig.exe;
            detFg = true;
            // Not the window's pid: a launcher window can carry the game's title
            // while the game runs in its own process. The pid lookup below takes
            // the process that actually carries the game's name.
            break;
          }
        }
      }
    }
    // Generalised detection, after the named list had its say: a process that
    // is genuinely presenting frames and owns the foreground window is a game,
    // whatever it is called. The evidence is the display stack's own present
    // events (the source PresentMon reads), so Battlefield, Call of Duty and a
    // title released tomorrow all work without being added anywhere.
    if (det.empty() && fg) {
      DWORD fpid = 0;
      GetWindowThreadProcessId(fg, &fpid);
      auto it = pidName.find(fpid);
      // A game owns its screen: the window must cover most of its monitor (full
      // screen or borderless), which rules out video in a small window, a
      // wallpaper engine behind the desktop and other casual frame drawers.
      bool coversScreen = false;
      {
        RECT wr{};
        HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (mon && GetWindowRect(fg, &wr) && GetMonitorInfoW(mon, &mi)) {
          const double wa = (double)(wr.right - wr.left) * (wr.bottom - wr.top);
          const double ma = (double)(mi.rcMonitor.right - mi.rcMonitor.left) * (mi.rcMonitor.bottom - mi.rcMonitor.top);
          // A game takes the whole monitor, taskbar included. A maximised
          // window stops at the taskbar, and that difference is the whole
          // reason an ordinary application used to look like a game.
          coversScreen = ma > 0 && wa >= 0.97 * ma;
        }
      }
      const std::string fname = (it != pidName.end()) ? it->second : std::string();
      bool excluded = IsDesktopDrawer(fname);
      if (!excluded && !fname.empty())
        for (const auto& g : pol->gameExclude)
          if (g == fname) {
            excluded = true;
            break;
          }
      const bool known = !fname.empty() && pol->games.count(fname) > 0;
      candidate = !excluded && (known || coversScreen);
      // A program he named as a game is one, whether or not it is presenting
      // this second: a game loading a level is still a game.
      bool presents = known;
      if (candidate && !presents) {
        for (uint32_t hp : sensors::PresentingPids(30.0)) {
          if (hp == fpid) {
            presents = true;
            break;
          }
        }
      }
      // Sustained, not momentary: three detection passes (about three seconds) at
      // 30 fps or more. A video that starts, a window dragged fullscreen or a
      // one-off animation never gets there; a game's render loop always does.
      if (presents) {
        if (presentPid_ == fpid) {
          presentStreak_++;
        } else {
          presentPid_ = fpid;
          presentStreak_ = 1;
        }
        if (presentStreak_ >= 3) {
          det = it->second;
          detFg = true;
          detPid = fpid;
        }
      } else {
        presentPid_ = 0;
        presentStreak_ = 0;
      }
    }
    // A game the list already names gets its pid here, from the window in front
    // or from the running process itself. Recording the pid only on the
    // generalised path is what left the overlay's FPS at "--" for every title a
    // user had written down: no pid meant no frame-event session at all.
    if (!detPid && !det.empty()) {
      for (const auto& kv : pidName)
        if (kv.second == det) {
          detPid = kv.first;
          break;
        }
    }
    gamePid_.store(detPid);
    {
      std::lock_guard<std::mutex> dl(detMu_);
      detected_ = det;
      detFg_ = detFg;
      launcher_ = launcher;
    }
    // The overlay's numbers are read in the process that outlives the window:
    // fps from the present events of the game on screen, plus the machine around
    // it. The window only draws what it is told.
    if (std::chrono::duration<double>(now - lastSensors).count() >= 1.0) {
      lastSensors = now;
      const uint32_t gpid = gamePid_.load();
      // The session has to run whenever the overlay might draw, not only once a
      // pid is known: a pid is one of the things only a running session can
      // produce, so gating the start on it was a deadlock, and a game the list
      // already named never got one at all. It runs while a game is known or
      // engaged and for fifteen seconds after, so an alt-tab does not tear it
      // down and rebuild it.
      //
      // A fullscreen candidate also keeps it running: that is the only way the
      // present-driven detector can ever answer, and it is what lets an unnamed
      // game be recognised. Browsers, players, launchers and desktop drawers are
      // not candidates, so a fullscreen video never reaches this.
      const bool wantFrames = gpid != 0 || !det.empty() || engaged_ || candidate;
      if (wantFrames) lastWantFrames = now;
      const bool keepFrames = wantFrames || std::chrono::duration<double>(now - lastWantFrames).count() < 15.0;
      if (keepFrames) {
        sensors::SetFrameTimingPid(gpid);
        // Retrying a start that keeps failing every second is noise: five tries,
        // then wait until a game shows up again.
        if (!sensorsStarted && etwFails_ < 5) {
          sensorsStarted = sensors::StartFrameTiming();
          if (!sensorsStarted) etwFails_++;
        }
      } else if (sensorsStarted) {
        // Nothing to measure: the session has no reason to keep the display
        // stack logging for it, so it stops.
        sensors::StopFrameTiming();
        sensorsStarted = false;
        etwFails_ = 0;
      }
      sensors::Snapshot sn = sensors::Read(gpid);
      std::lock_guard<std::mutex> sl(snapMu_);
      snap_ = sn;
    }
    // game mode ends when the game it was entered for is gone
    if (engaged_) {
      std::string eg;
      {
        std::lock_guard<std::mutex> dl(detMu_);
        eg = engagedGame_;
      }
      if (!eg.empty() && !running.count(eg)) { engaged_ = false; autoEngaged_ = false; }
    }
    bool pingActive = pingActive_;

    // Windows' own table is the only way to attribute a connection that was
    // already up before this process started: the driver reports the ones it
    // sees being established, and nothing reports the rest. Two seconds was
    // long enough for a blocked or choked program to pull several megabytes
    // before its ports were known - measured at 2,156,153 bytes of a download
    // the user had asked to be cut, and 10,559,488 on a blocked program. While
    // anything is being enforced the table is read four times a second; idle it
    // stays at two seconds, because an app that is not narrowing anything has no
    // reason to poll Windows.
    bool hasRules = false;
    {
      std::lock_guard<std::mutex> lk(polMu_);
      if (policy_)
        for (const auto& kv : policy_->rules)
          if (kv.second.block || kv.second.downKB > 0 || kv.second.upKB > 0) {
            hasRules = true;
            break;
          }
    }
    const bool narrowing =
        chokeOn_.load(std::memory_order_relaxed) || engaged_ || panic_ || hasRules;
    const double fbPeriod = narrowing ? 0.1 : 2.0;
    if (std::chrono::duration<double>(now - lastFallback).count() > fbPeriod) {
      refreshFallback();
      lastFallback = now;
    }
    if (std::chrono::duration<double>(now - lastFlowSweep_).count() > 10.0) {
      lastFlowSweep_ = now;
      // Sweep what Windows never reported as closed: five minutes of silence
      // ends an entry, and thirty seconds of silence is enough to ask whether
      // the process is still there. OpenProcess is kept out of the lock.
      std::vector<std::pair<uint64_t, uint32_t>> ask;
      {
        std::lock_guard<std::mutex> lk(flowMu_);
        for (auto it = flows_.begin(); it != flows_.end();) {
          double silent = std::chrono::duration<double>(now - it->second.seen).count();
          if (silent > 300.0) {
            it = flows_.erase(it);
          } else {
            if (silent > 30.0) ask.push_back({it->first, it->second.pid});
            ++it;
          }
        }
      }
      for (auto& a : ask) {
        if (PidAlive(a.second)) continue;
        std::lock_guard<std::mutex> lk(flowMu_);
        auto it = flows_.find(a.first);
        if (it != flows_.end() && it->second.pid == a.second) flows_.erase(it);
      }
    }
    if (light_) {
      // No packets pass through us in light mode, so the app list is built from
      // the connections Windows reports. Speeds cannot be measured this way.
      std::unordered_set<uint32_t> pids;
      {
        std::lock_guard<std::mutex> lk(fbMu_);
        for (auto& kv : fallback_) pids.insert(kv.second);
      }
      for (uint32_t pid : pids)
        if (pid > 4 && pid != selfPid_) getProc(pid);
    }

    // Process identification runs on resolveLoop, woken by flow events and
    // first packets. controlLoop only re-applies policy to the known list.
    std::vector<std::shared_ptr<Proc>> list;
    {
      std::lock_guard<std::mutex> lk(procMu_);
      for (auto& kv : procs_) list.push_back(kv.second);
    }
    double td = 0, tu = 0;
    uint64_t qDown = 0, qUp = 0;
    std::vector<std::pair<std::string, std::pair<uint64_t, uint64_t>>> qDeltas;
    for (auto& p : list) {
      applyPolicy(*p, *pol, pingActive);
      uint64_t u = p->up, d = p->down;
      // The quota counts what the connection is billed for: everything except
      // traffic that never leaves the machine or the LAN.
      uint64_t qu = p->qUp, qd = p->qDown;
      if (qu > p->prevQUp || qd > p->prevQDown) {
        uint64_t du = qu - p->prevQUp, dd = qd - p->prevQDown;
        qDeltas.push_back({p->name, {dd, du}});
        qDown += dd;
        qUp += du;
      }
      p->prevQUp = qu;
      p->prevQDown = qd;
      double ub = (double)(u - p->prevUp) / dt, db = (double)(d - p->prevDown) / dt;
      p->prevUp = u;
      p->prevDown = d;
      p->upBps = p->upBps * 0.5 + ub * 0.5;
      p->downBps = p->downBps * 0.5 + db * 0.5;
      if (ub > 0 || db > 0) p->lastActive = now;
      td += p->downBps;
      tu += p->upBps;
    }
    totDown_ = td;
    totUp_ = tu;
    // Once a second: which flow is the match server, and what the wire to it
    // costs. The detected game process is the only one ranked.
    matchping::SetGamePid(gamePid_.load());
    matchping::Tick(GetTickCount64());
    {
      std::lock_guard<std::mutex> ql(quotaMu_);
      for (auto& q : qDeltas) quota_.add(q.first, q.second.first, q.second.second);
      quota_.addMachine(qDown, qUp);
    }
    updateStats(qDeltas);
    logDecisions(list, *pol);
    updateQuotas(list, *pol, pingActive, dt);
    if (std::chrono::duration<double>(now - lastStatsFlush_).count() > 30.0) {
      lastStatsFlush_ = now;
      flushStats();
    }
    if (std::chrono::duration<double>(now - lastConnPrune_).count() > 30.0) {
      lastConnPrune_ = now;
      double nowS = std::chrono::duration<double>(now.time_since_epoch()).count();
      std::lock_guard<std::mutex> cl(connMu_);
      connBuckets_.prune(nowS, 300.0);
    }
    updatePriorities(list, *pol, pingActive);
    // What the guard needs to know: was anything of ours sending while it was
    // slowing apps? If nothing was, slowing apps cannot be the fix.
    double bgNow = 0;
    for (auto& p : list)
      if (!p->isGame && !p->allowed && p->name != "flowlock.exe" && !IsEssentialName(p->name))
        bgNow += p->upBps + p->downBps;
    guard_.setBusy(bgNow > 16.0 * 1024.0);
    // The intercept handle exists only while there is narrowing to enforce;
    // the rest of the time the passive tap keeps the counters at zero cost.
    if (!light_) {
      bool want = false;
      for (auto& p : list)
        if (p->blocked || p->limUp.load() > 0 || p->limDown.load() > 0) {
          want = true;
          break;
        }
      // A configured rule is narrowing work whether or not the program it names
      // is running yet. Waiting for the program to appear left the intercept
      // shut while it downloaded: a blocked program launched after FlowLock
      // still pulled 6,373,376 bytes before the cut landed, because nothing
      // policed it until the app noticed it. With a rule configured the handle is
      // open, so the first packet of a new program is already policed.
      if (!want) {
        std::lock_guard<std::mutex> lk(polMu_);
        if (policy_)
          for (const auto& kv : policy_->rules)
            if (kv.second.block || kv.second.downKB > 0 || kv.second.upKB > 0) {
              want = true;
              break;
            }
      }
      // Local ports of every never-narrowed process: excluded from the
      // intercept in the kernel (they never wait for the app) and counted by
      // the passive tap instead. Capped: an overlong filter falls back to the
      // full one, which is correct, just not as fast.
      std::unordered_set<uint32_t> protPids;
      for (auto& p : list)
        if (p->neverNarrow.load()) protPids.insert(p->pid);
      std::vector<std::pair<uint8_t, uint16_t>> ports;
      {
        std::lock_guard<std::mutex> lk(flowMu_);
        for (auto& kv : flows_)
          if (protPids.count(kv.second.pid))
            ports.emplace_back((uint8_t)(kv.first >> 32), (uint16_t)((kv.first >> 16) & 0xffff));
      }
      std::sort(ports.begin(), ports.end());
      ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
      if (ports.size() > 64) ports.resize(64);
      std::string key, inc, exc;
      for (auto& pr : ports) {
        const char* t = pr.first == 6 ? "tcp" : "udp";
        char buf[96];
        snprintf(buf, sizeof(buf), "%s.SrcPort == %u or %s.DstPort == %u", t, (unsigned)pr.second, t,
                 (unsigned)pr.second);
        key += buf;
        key += ';';
        if (!inc.empty()) inc += " or ";
        inc += '(';
        inc += buf;
        inc += ')';
        exc += " and !(";
        exc += buf;
        exc += ')';
      }
      std::string incF = inc.empty() ? "" : "((tcp or udp) and (" + inc + "))";
      std::string excF = std::string(kPlainFilter) + exc;
      ensureNetwork(want, key, incF, excF);
    }
    // forget dead idle processes
    std::lock_guard<std::mutex> lk(procMu_);
    for (auto it = procs_.begin(); it != procs_.end();) {
      bool dead = !alive.count(it->first);
      double idle = std::chrono::duration<double>(now - it->second->lastActive).count();
      if (dead && idle > 10.0) {
        std::lock_guard<std::mutex> ql(it->second->qm);
        if (it->second->lim[0].q.empty() && it->second->lim[1].q.empty())
          it = procs_.erase(it);
        else
          ++it;
      } else {
        ++it;
      }
    }
  }
}

void Engine::refreshFallback() {
  std::unordered_map<uint32_t, uint32_t> m;
  auto add = [&](uint8_t proto, DWORD portNet, DWORD pid) {
    m[((uint32_t)proto << 16) | ntohs((u_short)portNet)] = pid;
  };
  auto fetch = [&](bool tcp, ULONG af, auto&& cb) {
    ULONG size = 0;
    DWORD rc = tcp ? GetExtendedTcpTable(nullptr, &size, FALSE, af, TCP_TABLE_OWNER_PID_ALL, 0)
                   : GetExtendedUdpTable(nullptr, &size, FALSE, af, UDP_TABLE_OWNER_PID, 0);
    (void)rc;
    if (!size) return;
    std::vector<char> buf(size + 8192);
    size = (ULONG)buf.size();
    rc = tcp ? GetExtendedTcpTable(buf.data(), &size, FALSE, af, TCP_TABLE_OWNER_PID_ALL, 0)
             : GetExtendedUdpTable(buf.data(), &size, FALSE, af, UDP_TABLE_OWNER_PID, 0);
    if (rc == NO_ERROR) cb(buf.data());
  };
  fetch(true, AF_INET, [&](char* b) {
    auto* t = (PMIB_TCPTABLE_OWNER_PID)b;
    for (DWORD i = 0; i < t->dwNumEntries; i++) add(6, t->table[i].dwLocalPort, t->table[i].dwOwningPid);
  });
  fetch(true, AF_INET6, [&](char* b) {
    auto* t = (PMIB_TCP6TABLE_OWNER_PID)b;
    for (DWORD i = 0; i < t->dwNumEntries; i++) add(6, t->table[i].dwLocalPort, t->table[i].dwOwningPid);
  });
  fetch(false, AF_INET, [&](char* b) {
    auto* t = (PMIB_UDPTABLE_OWNER_PID)b;
    for (DWORD i = 0; i < t->dwNumEntries; i++) add(17, t->table[i].dwLocalPort, t->table[i].dwOwningPid);
  });
  fetch(false, AF_INET6, [&](char* b) {
    auto* t = (PMIB_UDP6TABLE_OWNER_PID)b;
    for (DWORD i = 0; i < t->dwNumEntries; i++) add(17, t->table[i].dwLocalPort, t->table[i].dwOwningPid);
  });
  std::lock_guard<std::mutex> lk(fbMu_);
  fallback_.swap(m);
}

std::vector<ProcRow> Engine::snapshot() {
  std::shared_ptr<const Policy> pol;
  {
    std::lock_guard<std::mutex> lk(polMu_);
    pol = policy_;
  }
  std::unordered_map<std::string, ProcRow> rows;
  {
    std::lock_guard<std::mutex> lk(procMu_);
    for (auto& kv : procs_) {
      Proc& p = *kv.second;
      ProcRow& r = rows[p.name];
      r.name = p.name;
      if (r.path.empty()) r.path = p.path;
      r.instances++;
      r.downBps += p.downBps;
      r.upBps += p.upBps;
      r.totalDown += p.down;
      r.totalUp += p.up;
      r.blocked = r.blocked || p.blocked;
      r.throttled = r.throttled || p.throttled;
      if (p.saver) r.saver = p.saver;
      r.choke = p.choke.load(std::memory_order_relaxed);
      r.isGame = r.isGame || p.isGame;
      r.allowed = r.allowed || p.allowed;
      r.level = r.instances == 1 ? p.level : std::min(r.level, p.level);
    }
  }
  std::vector<ProcRow> out;
  out.reserve(rows.size());
  for (auto& kv : rows) out.push_back(std::move(kv.second));
  std::sort(out.begin(), out.end(), [](const ProcRow& a, const ProcRow& b) {
    bool aa = a.downBps + a.upBps > 1.0, ba = b.downBps + b.upBps > 1.0;
    if (aa != ba) return aa;
    return a.name < b.name;
  });
  return out;
}

std::vector<float> Engine::pingHistory() {
  // Thirty samples at 1Hz, as the mock labels it: one bucket per second over
  // the last thirty seconds, the worst probe in each bucket wins, so a 900ms
  // timeout is never averaged away by the good probe beside it. Empty leading
  // buckets are trimmed, so a freshly started app draws a short line instead
  // of thirty seconds of invented loss.
  const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  std::vector<float> out(30, -1.0f);
  std::lock_guard<std::mutex> lk(histMu_);
  for (const auto& e : hist_) {
    const double age = now - e.first;
    if (age < 0 || age >= 30.0) continue;
    const size_t idx = 29 - (size_t)age;
    float& slot = out[idx];
    if (slot < 0 || e.second > slot) slot = e.second;
  }
  size_t first = 0;
  while (first < out.size() && out[first] < 0) first++;
  return std::vector<float>(out.begin() + (long)first, out.end());
}

void Engine::pingLoop() {
  st("thread: pingLoop");
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
  HANDLE icmp = IcmpCreateFile();
  std::string target;
  IPAddr addr = 0;
  while (running_) {
    std::string want;
    int threshold;
    bool enabled;
    {
      std::lock_guard<std::mutex> lk(cfg_.m);
      want = cfg_.pingTarget;
      threshold = cfg_.pingThreshold;
      enabled = cfg_.pingGuard;
    }
    // What the guard measures: the server the game is actually on while a game
    // is engaged, the configured target otherwise. Reacting to a resolver's
    // round trip instead of the match server's is why the guard could not fix
    // his ping. matchping already finds the server from the game's busiest
    // flow, so the guard consumes that endpoint instead of inventing one.
    const uint32_t srv = gamePid_.load() ? matchping::Endpoint() : 0;
    if (srv) {
      const IPAddr a = htonl(srv);
      if (a != addr) {
        addr = a;
        target = "match server";
        guard_.reset();  // a different line: the old baseline and window mean nothing
      }
    } else if (want != target || addr == 0) {
      target = want;
      addr = 0;
      in_addr ia;
      if (inet_pton(AF_INET, target.c_str(), &ia) == 1) {
        addr = ia.S_un.S_addr;
      } else {
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        if (getaddrinfo(target.c_str(), nullptr, &hints, &res) == 0 && res) {
          addr = ((sockaddr_in*)res->ai_addr)->sin_addr.S_un.S_addr;
          freeaddrinfo(res);
        }
      }
      guard_.reset();  // relearn the normal level for the new target
    }
    pingOnServer_ = srv != 0 && addr != 0;
    double ms = -1;
    // While a game is engaged, measure what matchping already measures. Riot's
    // match servers do not answer ICMP, so probing the server address with
    // IcmpSendEcho returned nothing, the baseline never formed, and the guard sat
    // in Idle for the whole match - which is the "Ping Guard is on and does
    // nothing" he reported. matchping walks out a hop at a time and keeps the
    // last router that answers, so its round trip is a real number on a line that
    // does not answer pings.
    if (srv) {
      const std::string st = matchping::State();
      if (st == "match" || st == "gateway") {
        const double r = matchping::Rtt();
        if (r >= 0) ms = r;
      } else {
        // "silent": nothing answered at all. That is not a lost packet, so the
        // guard is given no sample rather than a fabricated loss.
        ms = -1;
      }
    } else if (icmp != INVALID_HANDLE_VALUE && addr != 0) {
      char payload[32] = "FlowLockPingPayload0123456789";
      char reply[sizeof(ICMP_ECHO_REPLY) + 64];
      DWORD n = IcmpSendEcho(icmp, addr, payload, sizeof(payload), nullptr, reply, sizeof(reply), 400);
      // Only a real reply counts. A probe that timed out is a lost probe, and
      // the guard has to see that instead of the last good number standing in
      // for a line that stopped answering.
      if (n > 0 && ((ICMP_ECHO_REPLY*)reply)->Status == IP_SUCCESS)
        ms = (double)((ICMP_ECHO_REPLY*)reply)->RoundTripTime;
    }
    {
      std::lock_guard<std::mutex> lk(histMu_);
      hist_.push_back({std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),
                       (float)ms});
      while (hist_.size() > 800) hist_.pop_front();
    }
    if (ms >= 0) pingMs_ = ms;
    guard_.setThreshold(threshold);
    bool forced = forceGuard_.load();
    // On the match path a silent probe is no measurement at all, not a loss.
    const bool haveSample = !(srv && ms < 0 && matchping::State() == "silent");
    bool changed = haveSample ? guard_.add(ms) : false;
    if (changed && enabled) LogGuard(guard_, ms, enabled, forced);
    // Off: the guard keeps learning what normal looks like (so the tab can
    // still show loss and jitter) but never touches another app.
    if (!enabled) guard_.disarm();
    pingActive_ = enabled && (forced || guard_.clamping());
    pingState_ = pingActive_ ? 1 : (enabled ? (int)guard_.state() : 0);
    pingLoss_ = guard_.lossPct();
    pingJitter_ = guard_.jitterMs();
    pingBase_ = guard_.normalMs();
    // Twice a second while the guard is on: a spike is caught in about a
    // second instead of two. Once a second when it is off.
    int waitMs = enabled ? 500 : 1000;
    for (int i = 0; i < waitMs / 100 && running_; i++) Sleep(100);
  }
  if (icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(icmp);
  WSACleanup();
}

Engine::MemStats Engine::memStats() {
  MemStats s;
  {
    std::lock_guard<std::mutex> lk(procMu_);
    s.procs = procs_.size();
  }
  {
    std::lock_guard<std::mutex> lk(flowMu_);
    s.flows = flows_.size();
  }
  {
    std::lock_guard<std::mutex> lk(fbMu_);
    s.fallback = fallback_.size();
  }
  {
    std::lock_guard<std::mutex> lk(pendMu_);
    s.pending = pending_.size();
  }
  {
    std::lock_guard<std::mutex> lk(connMu_);
    s.connBuckets = connBuckets_.size();
  }
  {
    std::lock_guard<std::mutex> lk(histMu_);
    s.pingSamples = hist_.size();
  }
  for (size_t i = 0; i < kRemoteSlots; i++)
    if (remoteKeys_[i].load(std::memory_order_relaxed)) s.remoteSlots++;
  s.activeSends = activeSends_.load();
  s.intercept = interceptOn_.load();
  s.sniff = sniffOn_.load();
  s.queueTimeMs = netQueueTimeMs_.load();
  return s;
}

std::string Engine::detectedGame() const {
  std::lock_guard<std::mutex> lk(detMu_);
  return detected_;
}

bool Engine::detectedForeground() const {
  std::lock_guard<std::mutex> dl(detMu_);
  return detFg_;
}

bool Engine::launcherRunning() const {
  std::lock_guard<std::mutex> lk(detMu_);
  return launcher_;
}

std::string Engine::engagedGame() const {
  std::lock_guard<std::mutex> lk(detMu_);
  return engagedGame_;
}

sensors::Snapshot Engine::sensorsSnapshot() const {
  std::lock_guard<std::mutex> lk(snapMu_);
  return snap_;
}

void Engine::engage(const std::string& game, bool autoMode) {
  autoEngaged_ = autoMode;
  {
    std::lock_guard<std::mutex> lk(detMu_);
    engagedGame_ = game.empty() ? detected_ : game;
  }
  engaged_ = true;
}

bool Engine::setAppRule(const std::string& exe, bool block) {
  if (exe.empty()) return false;
  std::lock_guard<std::mutex> lk(cfg_.m);
  cfg_.rules[exe].block = block;
  cfg_.dirty = true;
  return true;
}

void Engine::disengage() {
  engaged_ = false;
  autoEngaged_ = false;
  std::lock_guard<std::mutex> lk(detMu_);
  engagedGame_.clear();
}

Engine::PacketVerdicts Engine::packetVerdicts() const {
  PacketVerdicts v;
  v.noOwner = pkNoOwner_.load(std::memory_order_relaxed);
  v.systemStack = pkSystem_.load(std::memory_order_relaxed);
  v.policed = pkPoliced_.load(std::memory_order_relaxed);
  v.dropped = pkDropped_.load(std::memory_order_relaxed);
  return v;
}

uint64_t Engine::blockedPackets() {
  uint64_t n = 0;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_) n += kv.second->dropped.load(std::memory_order_relaxed);
  return n;
}

int Engine::blockedApps() {
  int n = 0;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_)
    if (kv.second->blocked && kv.second->name != "flowlock.exe") n++;
  return n;
}

int Engine::throttledApps() {
  int n = 0;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_)
    if (kv.second->throttled) n++;
  return n;
}

std::vector<std::string> Engine::blockedNames() {
  std::vector<std::string> out;
  std::lock_guard<std::mutex> lk(procMu_);
  for (auto& kv : procs_)
    if (kv.second->blocked && kv.second->name != "flowlock.exe") out.push_back(kv.second->name);
  return out;
}
