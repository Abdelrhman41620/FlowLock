// Screenshot harness: stand-ins for the modules the interface reads from.
// Every value here is invented demo data, shaped like the real thing so the
// drawing code takes its normal paths (rows, quotas, history, VPN, doctor).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "backend.h"
#include <cstdlib>
#include "config.h"
#include "core/doctor.h"
#include "core/quota.h"
#include "core/relays.h"
#include "core/stats.h"
#include "core/update.h"
#include "core/vpn.h"
#include "core/vpngate.h"
#include "ui/voicefix.h"

extern double g_harnessTime;  // advanced by the harness each frame

namespace {

struct FakeProc {
  const char* name;
  double baseDown, baseUp;  // bytes/s
  bool game, blocked, throttled, allowed;
  int instances;
};

// Ten running apps, the ones this machine actually shows.
const FakeProc kProcs[] = {
    {"valorant-win64-shipping.exe", 96.0 * 1024, 18.0 * 1024, true, false, false, true, 3},
    {"chrome.exe", 3.42 * 1048576, 186.0 * 1024, false, false, false, false, 14},
    {"steam.exe", 9.86 * 1048576, 92.4 * 1024, false, false, false, false, 6},
    {"discord.exe", 128.0 * 1024, 64.8 * 1024, false, false, false, true, 2},
    {"spotify.exe", 214.0 * 1024, 26.4 * 1024, false, false, true, false, 2},
    {"epicgameslauncher.exe", 0, 0, false, true, false, false, 1},
    {"msedge.exe", 486.0 * 1024, 41.0 * 1024, false, false, false, false, 4},
    {"WhatsApp.exe", 62.0 * 1024, 74.0 * 1024, false, false, false, false, 1},
    {"Telegram.exe", 380.0 * 1024, 22.0 * 1024, false, false, false, false, 1},
    {"OneDrive.exe", 1.9 * 1048576, 12.0 * 1024, false, false, false, false, 1},
};
constexpr int kProcCount = sizeof(kProcs) / sizeof(kProcs[0]);

double Wave(int i, double amp, double speed, double phase) {
  double t = g_harnessTime;
  return amp * (0.55 + 0.45 * std::sin(t * speed + phase + i * 0.7));
}

}  // namespace

double g_harnessTime = 0.0;

// ------------------------------------------------------------------ Backend --
Backend::Backend(Engine* e) : eng_(e) {}
Backend::~Backend() {}

std::string Backend::lastError() const { return ""; }
void Backend::loadConfig(Config&) {}
void Backend::saveConfig(Config&) {}

std::vector<ProcRow> Backend::snapshot() {
  std::vector<ProcRow> rows;
  for (int i = 0; i < kProcCount; i++) {
    const FakeProc& p = kProcs[i];
    ProcRow r;
    r.name = p.name;
    r.instances = p.instances;
    r.downBps = p.blocked ? 0.0 : Wave(i, p.baseDown, 0.9 + 0.07 * i, i * 1.3);
    r.upBps = p.blocked ? 0.0 : Wave(i + 5, p.baseUp, 1.1 + 0.05 * i, i * 0.9);
    r.totalDown = (uint64_t)(p.baseDown * 90);
    r.totalUp = (uint64_t)(p.baseUp * 90);
    r.blocked = p.blocked;
    r.throttled = p.throttled;
    r.isGame = p.game;
    r.allowed = p.allowed;
    // Scripted so the Save Mode page has something to list: the first two
    // processes are held back, the third is the one in front.
    r.saver = i < 2 ? 1 : (i == 2 ? 2 : 0);
    rows.push_back(r);
  }
  return rows;
}

double Backend::totalDownBps() const {
  return (13.2 + 1.9 * std::sin(g_harnessTime * 0.55) + 0.5 * std::sin(g_harnessTime * 2.3)) * 1048576;
}
double Backend::totalUpBps() const {
  return (470.0 + 90.0 * std::sin(g_harnessTime * 0.7 + 1.1) + 22.0 * std::sin(g_harnessTime * 3.1)) * 1024;
}
double Backend::lineDownBps() const { return 30.0 * 1048576; }
double Backend::lineUpBps() const { return 5.0 * 1048576; }
bool Backend::prioClamping() const { return false; }
int Backend::saverDoState() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_SAVERDO");
  if (m && std::string(m) == "fail") return 2;
  if (m && std::string(m) == "off") return 0;
  return 1;
}
uint32_t Backend::saverDoKB() const { return 64; }
std::string Backend::saverInFront() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_SAVERFG");
  if (m && std::string(m) == "none") return std::string();
  return kProcCount > 2 ? kProcs[2].name : std::string("chrome.exe");
}
bool Backend::chokeOn() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_CHOKE");
  return m && std::string(m) != "0";
}
std::vector<std::string> Backend::chokeExempt() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_CHOKE");
  if (!m || std::string(m) == "0") return {};
  if (std::string(m) == "none") return {};
  // The set a person would actually see: the program he is working in, a
  // browser, and a game launcher, in the order the page prints them.
  return {"chrome.exe", "discord.exe", "steam.exe", "valorant-win64-shipping.exe"};
}
std::vector<std::string> Backend::chokeCutNames() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_CHOKE");
  if (!m || std::string(m) == "0") return {};
  // What the page shows under the count: the programs getting nothing, so the
  // one press that lets one back in has a name beside it.
  return {"telegram.exe", "spotify.exe", "epicgameslauncher.exe"};
}
int Backend::chokeCut() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_CHOKE");
  if (!m || std::string(m) == "0") return 0;
  return 14;
}
int Backend::chokeUnattributed() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_CHOKE");
  if (!m || std::string(m) == "0") return 0;
  return 3;
}
bool Backend::measureLineNow() { return true; }
bool Backend::measuringLine() const { return false; }
// Scripted so every state of the speed screen can be looked at: idle, both
// halves running, a finished run, and a run that measured nothing.
LineTestInfo Backend::lineTest() const {
  const char* m = std::getenv("FLOWLOCK_FAKE_LINETEST");
  const std::string mode = m ? m : "idle";
  LineTestInfo li;
  if (mode == "down") li.phase = 1;
  else if (mode == "up") li.phase = 2;
  else if (mode == "done") {
    li.phase = 3;
    li.downBps = 62.4 * 1048576.0;
    li.upBps = 18.7 * 1048576.0;
    li.atUnix = (double)std::time(nullptr) - 120;
  } else if (mode == "failed") {
    li.phase = 4;
    li.failCode = 1;
  }
  return li;
}
bool Backend::running() const { return true; }
bool Backend::panic() const { return false; }
void Backend::setPanic(bool) {}
bool Backend::engaged() const { return true; }
std::string Backend::engagedGame() const { return "valorant-win64-shipping.exe"; }
std::string Backend::detectedGame() const { return "valorant-win64-shipping.exe"; }
bool Backend::detectedForeground() const { return true; }
bool Backend::launcherRunning() const { return false; }
void Backend::engage(const std::string&, bool) {}
bool Backend::autoEngaged() const { return false; }
double Backend::osdFps() const { return 244; }
uint32_t Backend::osdGamePid() const { return 4192; }
double Backend::osdCpuPct() const { return 61; }
double Backend::osdRamUsedMb() const { return 12.4 * 1024; }
double Backend::osdGpuPct() const { return 78; }
double Backend::osdCpuTempC() const { return 61; }
void Backend::disengage() {}
bool Backend::pingGuardActive() const { return false; }
double Backend::pingMs() const { return 38; }
double Backend::matchRtt() const { return 41; }
std::string Backend::matchState() const { return "match"; }
std::string Backend::matchIp() const { return "185.40.64.21"; }
double Backend::pingBaseline() const { return 21; }
int Backend::pingState() const { return 1; }
double Backend::pingLossPct() const { return 0.4; }
double Backend::pingJitterMs() const { return 4.2; }
std::vector<float> Backend::pingHistory() {
  std::vector<float> h;
  for (int i = 0; i < 120; i++) {
    double v = 34 + 9 * std::sin(i * 0.21) + 4 * std::sin(i * 0.73);
    h.push_back((float)v);
  }
  return h;
}
bool Backend::interceptOn() const { return true; }
bool Backend::sniffOn() const { return false; }
int Backend::blockedApps() const { return 1; }
int Backend::throttledApps() const { return 1; }
std::vector<std::string> Backend::blockedNames() { return {"epicgameslauncher.exe"}; }
bool Backend::light() const { return false; }
int Backend::lightBlocked() const { return 0; }
int Backend::lightThrottled() const { return 0; }
std::string Backend::lightError() { return ""; }
std::string Backend::lightWantList() { return ""; }
size_t Backend::connTracked() const { return 12; }

std::vector<quota::Status> Backend::quotaStatus() {
  std::vector<quota::Status> v;
  quota::Status a;
  a.id = "q1";
  a.app = "*";
  a.used = (uint64_t)(96.4 * 1024 * 1024 * 1024);
  a.limit = (uint64_t)(140.0 * 1024 * 1024 * 1024);
  a.reached = false;
  a.action = quota::Notify;
  v.push_back(a);
  quota::Status b;
  b.id = "q2";
  b.app = "steam.exe";
  b.used = (uint64_t)(41.2 * 1024 * 1024 * 1024);
  b.limit = (uint64_t)(50.0 * 1024 * 1024 * 1024);
  b.reached = false;
  b.action = quota::Throttle;
  v.push_back(b);
  return v;
}
std::vector<quota::Event> Backend::takeQuotaEvents() { return {}; }
void Backend::resetQuota(const std::string&) {}

std::vector<stats::Day> Backend::appHistory(const std::string&) {
  std::vector<stats::Day> v;
  int64_t today = 20727;  // 2026-12-25
  for (int i = 13; i >= 0; i--) {
    stats::Day d;
    d.day = today - i;
    d.down = (uint64_t)((3.0 + 2.4 * std::sin(i * 0.8) + 0.6 * i) * 1073741824.0);
    d.up = (uint64_t)((0.4 + 0.3 * std::sin(i * 1.1)) * 1073741824.0);
    v.push_back(d);
  }
  return v;
}
std::vector<std::string> Backend::historyApps() {
  return {"chrome.exe", "steam.exe", "valorant-win64-shipping.exe", "discord.exe", "spotify.exe"};
}
std::vector<stats::Entry> Backend::recentConnections(size_t max) {
  const char* apps[] = {"chrome.exe", "steam.exe", "discord.exe", "epicgameslauncher.exe", "OneDrive.exe"};
  const char* verdicts[] = {"allowed", "limited", "blocked", "game mode", "quota"};
  const char* rules[] = {"rule:chrome.exe", "quota:q2", "rule:epicgameslauncher.exe", "game mode", "quota:q1"};
  std::vector<stats::Entry> v;
  for (size_t i = 0; i < max && i < 24; i++) {
    stats::Entry e;
    e.ts = 1766700000 - (int64_t)i * 137;
    e.app = apps[i % 5];
    e.remote = "142.250.200.14";
    e.remotePort = (uint16_t)(443 + (i % 3));
    e.proto = 6;
    int k = (int)(i % 5);
    e.verdict = k == 0 ? stats::Verdict::Allowed
                : k == 1 ? stats::Verdict::Limited
                : k == 2 ? stats::Verdict::Blocked
                : k == 3 ? stats::Verdict::GameMode
                         : stats::Verdict::QuotaBlocked;
    e.rule = rules[k];
    v.push_back(e);
  }
  return v;
}
bool Backend::exportTo(const std::string&, std::string&) { return true; }
void Backend::ShowUi() {}
void Backend::HideUi() {}
void Backend::historyCacheSizes(size_t* a, size_t* d, size_t* c) const {
  if (a) *a = 0;
  if (d) *d = 0;
  if (c) *c = 0;
}

// ------------------------------------------------------------------- Doctor --
void Doctor::start(int) {}
void Doctor::cancel() {}
DoctorSnapshot Doctor::snapshot() {
  DoctorSnapshot s;
  s.done = true;
  s.progress = 1.0f;
  s.verdict = Verdict::Healthy;
  s.adapter = "Realtek PCIe GbE Family Controller";
  s.in.haveGateway = true;
  s.in.wifi = false;
  s.in.gw.sent = 45; s.in.gw.lost = 0; s.in.gw.avg = 1.2; s.in.gw.jitter = 0.4; s.in.gw.maxMs = 3;
  s.in.net[0].sent = 45; s.in.net[0].lost = 0; s.in.net[0].avg = 24.6; s.in.net[0].jitter = 2.1; s.in.net[0].maxMs = 41;
  // A healthy verdict with a lost probe in the table was the harness telling two
  // stories at once: the real Judge() calls any loss at or above 1.5% a problem.
  s.in.net[1].sent = 45; s.in.net[1].lost = 0; s.in.net[1].avg = 27.3; s.in.net[1].jitter = 3.4; s.in.net[1].maxMs = 55;
  return s;
}
void Doctor::demo(int) {}
Verdict Judge(const DoctorInput&) { return Verdict::Healthy; }
const char* VerdictKey(Verdict) { return "doc_v_ok"; }
std::string DoctorJson(const DoctorSnapshot&) { return "{}"; }

// ----------------------------------------------------------------- VoiceFix --
TalkUInfo DetectTalkU() {
  TalkUInfo t;
  t.installed = false;
  return t;
}
std::wstring TalkUDownloadPath() { return L"/tmp/talku-setup.exe"; }
bool FetchTalkURelease(TalkURelease&, std::string& err) { err = "harness"; return false; }
bool DownloadTalkU(const TalkURelease&, const std::wstring&, std::atomic<uint64_t>*, std::atomic<uint64_t>*,
                   std::string& err) {
  err = "harness";
  return false;
}
bool Sha256FileHex(const std::wstring&, std::string& hex, std::string& err) {
  hex = std::string(64, '0');
  (void)err;
  return true;
}

// -------------------------------------------------------------------- relays --
namespace relays {
namespace {
std::string g_sel = "JP";
std::vector<Country> g_list = {
    {"JP", "Japan", 1204},     {"KR", "Korea Republic of", 412}, {"TH", "Thailand", 208},
    {"US", "United States", 96}, {"DE", "Germany", 74},        {"NL", "Netherlands", 61},
    {"TR", "Turkey", 38},      {"EG", "Egypt", 4},             {"VN", "Viet Nam", 210},
};
Snapshot g_snap;
}  // namespace
std::string CachePathText() { return "C:/ProgramData/FlowLock/relays.txt"; }
std::string LastHost() { return "www.vpngate.net"; }
std::string LastError() { return ""; }
uint64_t LastTryUnix() { return 1766700000; }
Snapshot Current() {
  g_snap.countries = g_list;
  g_snap.have = true;
  g_snap.stale = false;
  g_snap.relays = 2307;
  g_snap.fetchedAt = 1766700000;
  return g_snap;
}
void Tick() {}
void RefreshAsync() {}
bool RefreshNow() { return true; }
std::string SelectedCode() { return g_sel; }
void Select(const std::string& c) { g_sel = c; }
bool FindSelected(Country* out) {
  for (const auto& c : g_list)
    if (c.code == g_sel) {
      if (out) *out = c;
      return true;
    }
  return false;
}
bool MissingRelay() { return false; }
int TotalRelays() { return 2307; }
std::vector<vpngate::Relay> Relays() {
  vpngate::Relay r;
  r.host = "public-vpn-136";
  r.ip = "203.0.113.42";
  r.countryCode = "JP";
  r.countryLong = "Japan";
  r.proto = "tcp";
  r.port = 443;
  r.ping = 78;
  r.speed = 42000000;
  return {r};
}
bool PickRelay(const std::string&, vpngate::Relay& out) {
  out = Relays()[0];
  return true;
}
void SetHttpsOnly(bool) {}
bool HttpsOnly() { return true; }
void UseDemoList() {}
void DebugSet(const std::vector<Country>& list, bool have, bool stale) {
  g_list = list;
  g_snap.have = have;
  g_snap.stale = stale;
}
}  // namespace relays

namespace vpngate {
const char* Endpoint() { return "https://www.vpngate.net/api/iphone/"; }
std::string NameArabic(const std::string& code) {
  if (code == "JP") return "اليابان";
  if (code == "KR") return "كوريا";
  if (code == "TH") return "تايلاند";
  if (code == "US") return "أمريكا";
  if (code == "DE") return "ألمانيا";
  if (code == "NL") return "هولندا";
  if (code == "TR") return "تركيا";
  if (code == "EG") return "مصر";
  if (code == "VN") return "فيتنام";
  return code;
}
}  // namespace vpngate

// ----------------------------------------------------------------------- vpn --
namespace vpn {
namespace {
State g_state = State::Ready;
std::string g_loc = "JP";
}  // namespace
Stage GetStage() { return Stage::Idle; }
std::string StageRelay() { return ""; }
std::string StageTransport() { return ""; }
std::string LastTransport() { return "l2tp"; }
std::string Detail() { return ""; }
std::string Mode() { return "l2tp"; }
void SetMode(const std::string&) {}
bool OvpnAvailable() { return true; }
std::string DispatchTrace() { return ""; }
std::string LocationId() { return g_loc; }
void SelectLocation(const std::string& c) { g_loc = c; }
bool Configured() { return true; }
const char* ProblemKey() { return ""; }
bool Start(const std::string&) { return true; }
void Stop() {}
State GetState() { return g_state; }
const char* ErrorKey() { return ""; }
std::string RelayHost() { return ""; }
void Shutdown() {}
}  // namespace vpn

// ------------------------------------------------------------------ updater --
namespace updater {
namespace {
Ui g_ui;
}
Ui GetUi() {
  g_ui.phase = Phase::UpToDate;
  g_ui.current = "1.8.1";
  return g_ui;
}
void SetUi(const Ui& u) { g_ui = u; }
void StartCheck(bool) {}
void StartInstall() {}
}  // namespace updater

// -------------------------------------------------------------------- stats --
namespace stats {
std::string DayText(int64_t day) {
  time_t t = (time_t)day * 86400;
  struct tm tmv {};
  localtime_r(&t, &tmv);
  char b[32];
  std::snprintf(b, sizeof b, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  return b;
}
const char* VerdictName(Verdict) { return "allowed"; }
}  // namespace stats

std::filesystem::path FlowLockDataDir() { return std::filesystem::path("C:/ProgramData/FlowLock"); }

// ------------------------------------------------------- remaining symbols --
#include "core/connlimit.h"
bool IsEssentialName(const std::string&) { return false; }
bool IsGameCompanion(const std::string&) { return false; }
namespace connlimit {
std::string ToText(uint32_t ip) {
  char b[32];
  std::snprintf(b, sizeof b, "%u.%u.%u.%u", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
  return b;
}
bool ParseCidr(const std::string&, uint32_t&, uint8_t&) { return false; }
bool Move(std::vector<Rule>&, int, int) { return true; }
}  // namespace connlimit

#include "imgui.h"
#include "windows.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
// The platform backends are never initialised in the harness.
bool ImGui_ImplWin32_Init(void*) { return true; }
void ImGui_ImplWin32_Shutdown() {}
void ImGui_ImplWin32_NewFrame() {}
LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM) { return 0; }
bool ImGui_ImplDX11_Init(ID3D11Device*, ID3D11DeviceContext*) { return true; }
void ImGui_ImplDX11_Shutdown() {}
void ImGui_ImplDX11_NewFrame() {}
void ImGui_ImplDX11_RenderDrawData(ImDrawData*) {}
