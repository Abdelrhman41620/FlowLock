#include <windows.h>
#include <shellapi.h>
#include <psapi.h>
#include <shlobj.h>
#include <d3d11.h>
#include <dxgi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>
#include <memory>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <thread>
#include <vector>
#include "config.h"
#include "core/engine.h"
#ifdef FLOWLOCK_WEB_UI
#include "webui/host.h"
#endif
#include "core/sensors.h"
#include "core/update.h"
#include "core/appupdate.h"
#include "core/doctor.h"
#include "core/light.h"
#include "core/ovpn.h"
#include "core/vpn.h"
#include "core/relays.h"
#include "core/vpngate.h"
#include "core/netguard.h"
#include "core/tunnel.h"
#include "core/tunnelmask.h"
#include "core/priority.h"
#include "core/priority_selftest.h"
#include "core/quota_selftest.h"
#include "core/connlimit_selftest.h"
#include "core/stats_selftest.h"
#include "core/matchping_selftest.h"
#include "core/sensors_selftest.h"
#include "core/saver_selftest.h"
#include "core/ipc.h"
#include "core/ipc_selftest.h"
#include "service.h"
#include "backend.h"
#include "core/linebw.h"
#include "nlohmann/json.hpp"
#include "core/snapshotjson.h"
#include "ui/app_ui.h"
#include "ui/voicefix.h"
#include "ui/i18n.h"
#include "ui/osd.h"
extern int g_gameScrollDemo;
#include "ui/overlay.h"
#include "util.h"

namespace {
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_SHOWUI = WM_APP + 2;
constexpr UINT WM_UPDATE_QUIT = WM_APP + 4;
// Brings the built-in window up while the web window is the surface.
constexpr UINT WM_SHOWBUILTIN = WM_APP + 5;
constexpr UINT_PTR TIMER_TICK = 1;
// The overlay has its own, faster timer: every number it shows is refreshed from
// the service several times a second, so a redraw at the same pace is what makes
// the strip read as live. One redraw is a few hundred microseconds of GDI+.
constexpr UINT_PTR TIMER_OSD = 3;
constexpr int HOTKEY_PANIC = 1;
constexpr int HOTKEY_GAME = 2;
enum { ID_OPEN = 100, ID_PANIC, ID_QUIT, ID_GAME };

Config g_cfg;
Backend* g_back = nullptr;
AppState g_state;
UiRuntime g_ui;
HINSTANCE g_inst;
HWND g_tray = nullptr;
NOTIFYICONDATAW g_nid{};
UINT g_taskbarCreated = 0;

void Notify(const wchar_t* title, const wchar_t* text) {
  NOTIFYICONDATAW n = g_nid;
  n.uFlags = NIF_INFO;
  wcsncpy_s(n.szInfoTitle, title, _TRUNCATE);
  wcsncpy_s(n.szInfo, text, _TRUNCATE);
  n.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

// A quota reached 80% or its limit: say so once, in the app's language. Plain
// logical-order text: the tray balloon does its own right-to-left shaping.
void ShowQuotaEvents() {
  for (const auto& e : g_back->takeQuotaEvents()) {
    int lang;
    {
      std::lock_guard<std::mutex> lk(g_cfg.m);
      lang = g_cfg.lang;
    }
    std::wstring who = e.app == "*" ? (lang ? L"\u0627\u0644\u062c\u0647\u0627\u0632 \u0643\u0644\u0647" : L"Whole PC") : Widen(e.app);
    wchar_t buf[256];
    unsigned long long usedMB = e.used / (1024ull * 1024ull), limMB = e.limit / (1024ull * 1024ull);
    if (e.kind == quota::EventKind::Warn) {
      // Percent, not a fixed 80: 75, 90 and 98 each say something different
      // about how much of the bundle is left.
      if (lang)
        swprintf_s(buf, L"%ls: \u0627\u0633\u062a\u0647\u0644\u0643\u062a %d%% \u0645\u0646 \u0627\u0644\u062d\u0635\u0629 (%llu \u0645\u0646 %llu MB)",
                   who.c_str(), e.pct, usedMB, limMB);
      else
        swprintf_s(buf, L"%ls: %d%% of the quota used (%llu of %llu MB)", who.c_str(), e.pct, usedMB, limMB);
    } else {
      const wchar_t* act = e.action == quota::Block ? (lang ? L"\u062a\u0645 \u0627\u0644\u0625\u064a\u0642\u0627\u0641" : L"blocked")
                         : e.action == quota::Throttle ? (lang ? L"\u062a\u0645 \u0627\u0644\u062a\u0628\u0637\u064a\u0621" : L"slowed")
                                                      : (lang ? L"\u062a\u0646\u0628\u064a\u0647 \u0641\u0642\u0637" : L"notice only");
      swprintf_s(buf, lang ? L"%ls: \u062e\u0644\u0635\u062a \u0627\u0644\u062d\u0635\u0629 (%llu MB) - %ls" : L"%ls: quota reached (%llu MB) - %ls", who.c_str(), limMB, act);
    }
    Notify(lang ? L"FlowLock \u2013 \u0627\u0644\u062d\u0635\u0629" : L"FlowLock quota", buf);
  }
}

void AddTrayIcon() {
  g_nid = {};
  g_nid.cbSize = sizeof(g_nid);
  g_nid.hWnd = g_tray;
  g_nid.uID = 1;
  g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  g_nid.uCallbackMessage = WM_TRAY;
  g_nid.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
  wcscpy_s(g_nid.szTip, L"FlowLock");
  Shell_NotifyIconW(NIM_ADD, &g_nid);
}

void ShowUi() {
  // The client asks for the app list and the History tables again, and keeps
  // asking for status exactly as before: the tray and the OSD read that.
  if (g_back) g_back->ShowUi();
#ifdef FLOWLOCK_WEB_UI
  // When the web window is the surface, the tray, the hotkey and a second
  // launch all bring back the thing the person was looking at.
  if (WebUiStarted()) { ShowWebUi(); return; }
#endif
  if (g_ui.alive()) { g_ui.focus(); return; }
  g_ui.create(g_inst, &g_state);
}

// The built-in window, on request, while the web window is the surface. Some
// things will always live there, and he must not be locked out of his own app.
void ShowBuiltinUi() {
  if (g_back) g_back->ShowUi();
  if (g_ui.alive()) { g_ui.focus(); return; }
  g_ui.create(g_inst, &g_state);
}

void HideUi() {
  g_ui.destroy();
  // The History caches the window held are given back with it.
  if (g_back) g_back->HideUi();
  // give the memory back: the tray-only state is what keeps FlowLock tiny
  EmptyWorkingSet(GetCurrentProcess());
}

void TogglePanic() {
  bool on = !g_back->panic();
  g_back->setPanic(on);
  int lang;
  {
    std::lock_guard<std::mutex> lk(g_cfg.m);
    lang = g_cfg.lang;
  }
  Notify(L"FlowLock", Widen(Tr(on ? "panic_on" : "panic_off", lang)).c_str());
}

// A small machine-readable state file, so what the app thinks can be checked from
// outside (tests, support, a screenshot run) without reading the interface.
void WriteStatus(Config& cfg, Backend& eng, bool engineOk) {
  static DWORD last = 0;
  DWORD now = GetTickCount();
  if (last && now - last < 900) return;
  last = now;
  PWSTR p = nullptr;
  std::filesystem::path dir = L".";
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) {
    dir = std::filesystem::path(p) / L"FlowLock";
    CoTaskMemFree(p);
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  nlohmann::json j;
  j["version"] = FLOWLOCK_VERSION;
  j["build"] = FLOWLOCK_BUILD;
  j["engineOk"] = engineOk;
  // Which side owns the engine, and whether the window can still reach it. A
  // test outside the app can then tell a client from a second engine.
  j["serviceMode"] = eng.remote();
  j["serviceConnected"] = eng.connected();
  j["interceptOn"] = eng.interceptOn();
  j["sniffOn"] = eng.sniffOn();
  // The queue time the driver actually applied to the shaping handle, 0 while
  // that handle is shut. It is here so a test outside the app can read the
  // driver's own number instead of the one we asked for.
  j["memQueueTimeMs"] = eng.queueTimeMs();
  j["detectedGame"] = eng.detectedGame();
  j["detectedForeground"] = eng.detectedForeground();
  j["launcher"] = eng.launcherRunning();
  j["gameMode"] = eng.engaged();
  j["engagedGame"] = eng.engagedGame();
  j["blockedApps"] = eng.blockedApps();
  j["throttledApps"] = eng.throttledApps();
  j["blockedNames"] = eng.blockedNames();
  j["blockedPackets"] = eng.blockedPackets();
  {
    const auto v = eng.packetVerdicts();
    j["packetVerdicts"] = {{"noOwner", v.noOwner}, {"systemStack", v.systemStack},
                           {"policed", v.policed}, {"dropped", v.dropped}};
  }
  // (The rows themselves are published further down, in one array, with their
  // totals. Two writers of the same key is how one of them silently won.)
  j["pingMs"] = eng.pingMs();
  j["pingNormalMs"] = eng.pingBaseline();
  j["pingLossPct"] = eng.pingLossPct();
  j["pingJitterMs"] = eng.pingJitterMs();
  j["pingGuardState"] = eng.pingState();
  j["downBps"] = eng.totalDownBps();
  j["upBps"] = eng.totalUpBps();
  j["overlayVisible"] = OverlayVisible();
  j["lightMode"] = eng.light();
  j["lightBlocked"] = eng.lightBlocked();
  j["lightThrottled"] = eng.lightThrottled();
  j["lightError"] = eng.lightError();
  j["lightWant"] = eng.lightWantList();
  j["pid"] = (int)GetCurrentProcessId();
  j["prioClamping"] = eng.prioClamping();
  j["connTracked"] = (long long)eng.connTracked();
  j["saverDoState"] = eng.saverDoState();
  j["saverDoKB"] = (long long)eng.saverDoKB();
  j["saverInFront"] = eng.saverInFront();
  j["chokeOn"] = eng.chokeOn();
  j["chokeCut"] = eng.chokeCut();
  j["chokeUnattributed"] = eng.chokeUnattributed();
  {
    nlohmann::json ex = nlohmann::json::array();
    for (auto& n : eng.chokeExempt()) ex.push_back(n);
    j["chokeExempt"] = ex;
    nlohmann::json cn = nlohmann::json::array();
    for (auto& n : eng.chokeCutNames()) cn.push_back(n);
    j["chokeCutNames"] = cn;
  }
  j["lineDownKBs"] = (long long)(eng.lineDownBps() / 1024.0);
  j["lineUpKBs"] = (long long)(eng.lineUpBps() / 1024.0);
  {
    const LineTestInfo lt = eng.lineTest();
    j["ltPhase"] = lt.phase;
    j["ltDownBps"] = lt.downBps;
    j["ltUpBps"] = lt.upBps;
    j["ltAt"] = lt.atUnix;
    j["ltFail"] = lt.failCode;
  }
  {
    nlohmann::json qs = nlohmann::json::array();
    for (const auto& q : eng.quotaStatus())
      qs.push_back({{"id", q.id}, {"app", q.app}, {"usedMB", q.used / (1024ull * 1024ull)}, {"limitMB", q.limit / (1024ull * 1024ull)}, {"reached", q.reached}, {"action", q.action}});
    j["quotas"] = qs;
  }
  {
    nlohmann::json apps = nlohmann::json::array();
    for (const auto& r : eng.snapshot()) {
      if (r.downBps + r.upBps < 1024.0 && !r.throttled && r.choke != 2) continue;
      apps.push_back({{"name", r.name}, {"downBps", r.downBps}, {"upBps", r.upBps}, {"level", r.level},
                      {"blocked", r.blocked}, {"throttled", r.throttled}, {"saver", r.saver},
                      {"choke", r.choke}, {"totalDown", (long long)r.totalDown},
                      {"totalUp", (long long)r.totalUp}});
    }
    j["apps"] = apps;
  }
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    j["allowed"] = cfg.allow;
    j["strictCut"] = cfg.strictCut;
    j["overlay"] = cfg.overlay;
    j["lang"] = cfg.lang;
    j["pingGuard"] = cfg.pingGuard;
  }
  std::ofstream f(dir / L"status.json", std::ios::trunc);
  if (f) f << j.dump(2);
}

// Self-update, checked once per start. The user's model is "close FlowLock, open
// it, the change is there", so a newer build is fetched and applied silently and
// the app comes back by itself. It never runs under a game: the swap closes the
// app, which is the last thing a match needs.
//
// What it downloads is the installer, and only the installer.
std::mutex g_flowMutex;
updater::Info g_offer;
bool g_haveOffer = false;
bool g_busy = false;

void Progress(long long got, long long total) {
  updater::Ui u = updater::GetUi();
  u.phase = updater::Phase::Downloading;
  u.got = got;
  if (total > 0) u.size = total;
  updater::SetUi(u);
}

// The command line this app was started with, minus the exe: what the guard
// starts again once the update has landed.
std::wstring LaunchArgs() {
  const std::wstring line = GetCommandLineW();
  if (line.empty()) return std::wstring();
  if (line[0] == L'"') {
    const size_t close = line.find(L'"', 1);
    if (close == std::wstring::npos) return std::wstring();
    std::wstring rest = line.substr(close + 1);
    if (!rest.empty() && rest[0] == L' ') rest.erase(0, 1);
    return rest;
  }
  const size_t space = line.find(L' ');
  return space == std::wstring::npos ? std::wstring() : line.substr(space + 1);
}

// A check that could not answer is not an update that failed: nothing was
// downloaded and nothing on the machine changed.
void MarkCheckFailed(const std::string& error) {
  updater::Ui u;
  u.phase = updater::Phase::CheckFailed;
  u.error = error;
  u.current = FLOWLOCK_VERSION;
  updater::SetUi(u);
}

void MarkFailed(const std::string& error, const std::string& version) {
  updater::Ui u;
  u.phase = updater::Phase::Failed;
  u.error = error;
  u.version = version;
  u.current = FLOWLOCK_VERSION;
  updater::SetUi(u);
}

// The download and the swap. Runs on the update thread, never on the one that
// owns the window.
void InstallNow() {
  updater::Info info;
  {
    std::lock_guard<std::mutex> lk(g_flowMutex);
    if (!g_haveOffer) return;
    info = g_offer;
  }
  // Never under a game: the swap closes the app. The check waits the way it
  // always has, then gives up quietly if the game is still on.
  for (int i = 0; i < 240; i++) {
    if (!g_back) return;
    if (g_back->engaged() || !g_back->detectedGame().empty()) {
      std::this_thread::sleep_for(std::chrono::seconds(5));
      continue;
    }
    break;
  }
  {
    updater::Ui u = updater::GetUi();
    u.phase = updater::Phase::Downloading;
    u.got = 0;
    updater::SetUi(u);
  }
  // The small update first. When the feed carries the app's own archive, that
  // is what comes down - about a megabyte and a half instead of the whole
  // installer, and no VPN client or adapter driver in it. appupdate::Install
  // unpacks it beside the install folder, proves the new build starts before
  // anything is replaced, keeps the previous copy and puts it back if the new
  // build never comes up. A failure here falls through to the installer below,
  // so a feed with a bad archive costs one update attempt, never the app.
  if (info.hasApp) {
    const updater::Result a = updater::FetchApp(info);
    if (a.ok) {
      std::string appErr;
      if (appupdate::InstallBest(a.path, appupdate::SelfDir(), info.version, L"--tray",
                                 GetCurrentProcessId(), appErr)) {
        updater::Ui u = updater::GetUi();
        u.phase = updater::Phase::Installing;
        updater::SetUi(u);
        if (g_tray) PostMessageW(g_tray, WM_UPDATE_QUIT, 0, 0);
        return;
      }
      printf("UPDATE small-update-failed=%s\n", appErr.c_str());
    } else {
      printf("UPDATE small-update-fetch-failed=%s\n", a.error.c_str());
    }
  }
  // Otherwise the installer, the way every Windows updater that people already
  // trust does it: fetch it, check it, run it silently in place, and the app
  // comes back as the new version. The install replaces the copy that is
  // already here, so there is never a second copy of the app on the PC and
  // nothing to explain if it does not work: a refused or failed install leaves
  // the app that is here untouched.
  const updater::Result r = updater::Fetch(info);
  if (!r.ok) {
    MarkFailed(r.error, info.version);
    return;
  }
  wchar_t self[MAX_PATH] = L"";
  if (!GetModuleFileNameW(nullptr, self, MAX_PATH)) {
    MarkFailed("the app's own path could not be read", info.version);
    return;
  }
  std::string err;
  if (!updater::Run(r.path, self, err)) {
    MarkFailed(err, info.version);
    return;
  }
  updater::Ui u = updater::GetUi();
  u.phase = updater::Phase::Installing;
  updater::SetUi(u);
  if (g_tray) PostMessageW(g_tray, WM_UPDATE_QUIT, 0, 0);
}

// Reads the feed. manual = the person pressed the button, so a failure is shown
// and the install waits for a second press; otherwise a newer build is applied
// straight away, the way it has always worked.
void RunUpdate(bool manual) {
  // While a mode is on, FlowLock does not touch the network at all - not even
  // to look for its own update. The automatic check at start waits for a launch
  // with no mode on; a check he presses himself in About still runs, because
  // that is his decision and not the app spending his line on its own.
  if (!manual) {
    bool modeOn = false;
    {
      std::lock_guard<std::mutex> lk(g_cfg.m);
      modeOn = g_cfg.saverOn;
    }
    if (modeOn) {
      updater::Ui idle;
      idle.phase = updater::Phase::Idle;
      idle.current = FLOWLOCK_VERSION;
      updater::SetUi(idle);
      return;
    }
  }
  updater::Ui u;
  u.phase = updater::Phase::Checking;
  u.current = FLOWLOCK_VERSION;
  updater::SetUi(u);
  const updater::Info info = updater::Check(FLOWLOCK_VERSION);
  if (!info.ok) {
    if (info.unpublished) {
      // The feed itself says this release is not on offer. Nothing to install,
      // nothing to report: the same quiet state as a start with no news.
      updater::Ui idle;
      idle.phase = updater::Phase::Idle;
      idle.current = FLOWLOCK_VERSION;
      updater::SetUi(idle);
      return;
    }
    if (manual) {
      MarkCheckFailed(info.error);
    } else {
      updater::Ui idle;
      idle.phase = updater::Phase::Idle;
      idle.current = FLOWLOCK_VERSION;
      updater::SetUi(idle);
    }
    return;
  }
  if (!info.newer) {
    updater::Ui ok;
    ok.phase = updater::Phase::UpToDate;
    ok.version = info.version;
    ok.current = FLOWLOCK_VERSION;
    updater::SetUi(ok);
    return;
  }
  {
    std::lock_guard<std::mutex> lk(g_flowMutex);
    g_offer = info;
    g_haveOffer = true;
  }
  updater::Ui ready;
  ready.phase = updater::Phase::Ready;
  ready.version = info.version;
  // The card says what will actually come down: the small update when the feed
  // carries one, the installer when it does not. It used to promise the
  // installer either way, because that was the only thing the app ever fetched.
  ready.size = info.hasApp ? info.appSize : info.DownloadSize();
  ready.appOnly = info.hasApp;
  ready.current = FLOWLOCK_VERSION;
  ready.notes = info.notes;
  updater::SetUi(ready);  // the size is on screen before anything is downloaded
  if (!manual) InstallNow();
}

// A record an update left behind, and what this start should do with it.
void SettlePendingUpdate() {
  const std::wstring dir = appupdate::SelfDir();
  // This build is up: the update landed, and the previous copy can go.
  appupdate::FinishAfterLoad(dir);
  const std::wstring pending = appupdate::StateDir() + L"\\pending.json";
  if (GetFileAttributesW(pending.c_str()) == INVALID_FILE_ATTRIBUTES) return;
  // A record that is not this build's and has not moved in ten minutes is what
  // an abandoned update leaves; the guard's window has long passed.
  WIN32_FILE_ATTRIBUTE_DATA d{};
  if (!GetFileAttributesExW(pending.c_str(), GetFileExInfoStandard, &d)) return;
  FILETIME now{};
  GetSystemTimeAsFileTime(&now);
  ULARGE_INTEGER a, b;
  a.LowPart = now.dwLowDateTime;
  a.HighPart = now.dwHighDateTime;
  b.LowPart = d.ftLastWriteTime.dwLowDateTime;
  b.HighPart = d.ftLastWriteTime.dwHighDateTime;
  if (a.QuadPart > b.QuadPart + 10ull * 60ull * 10000000ull) DeleteFileW(pending.c_str());
}

void ToggleGameMode() {
  if (!g_back) return;
  int lang;
  {
    std::lock_guard<std::mutex> lk(g_cfg.m);
    lang = g_cfg.lang;
  }
  if (g_back->engaged()) {
    g_back->disengage();
    Notify(L"FlowLock", Widen(Tr("game_off", lang)).c_str());
    return;
  }
  std::string det = g_back->detectedGame();
  if (det.empty()) {
    Notify(L"FlowLock", Widen(Tr("no_game_notify", lang)).c_str());
    return;
  }
  g_back->engage(det);
  Notify(L"FlowLock", Widen(Tr("game_on", lang)).c_str());
}

void TrayMenu() {
  HMENU m = CreatePopupMenu();
  int lang;
  {
    std::lock_guard<std::mutex> lk(g_cfg.m);
    lang = g_cfg.lang;
  }
  AppendMenuW(m, MF_STRING, ID_OPEN, Widen(Tr("open", lang)).c_str());
  AppendMenuW(m, MF_STRING | (g_back->engaged() ? MF_CHECKED : 0), ID_GAME, L"Game mode (Ctrl+Alt+G)");
  AppendMenuW(m, MF_STRING | (g_back->panic() ? MF_CHECKED : 0), ID_PANIC, L"Panic Mute (Ctrl+Alt+M)");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_QUIT, L"Quit");
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(g_tray);
  UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_tray, nullptr);
  DestroyMenu(m);
  PostMessageW(g_tray, WM_NULL, 0, 0);
  if (cmd == ID_OPEN) ShowUi();
  else if (cmd == ID_GAME) ToggleGameMode();
  else if (cmd == ID_PANIC) TogglePanic();
  else if (cmd == ID_QUIT) PostQuitMessage(0);
}

LRESULT CALLBACK TrayProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == g_taskbarCreated && g_taskbarCreated) { AddTrayIcon(); return 0; }
  switch (m) {
    case WM_TRAY:
      if (l == WM_LBUTTONUP || l == WM_LBUTTONDBLCLK) ShowUi();
      else if (l == WM_RBUTTONUP) TrayMenu();
      return 0;
    case WM_SHOWUI: ShowUi(); return 0;
    case WM_SHOWBUILTIN: ShowBuiltinUi(); return 0;
    case WM_HOTKEY:
      if (w == HOTKEY_PANIC) TogglePanic();
      else if (w == HOTKEY_GAME) ToggleGameMode();
      return 0;
    case WM_TIMER:
      if (w == TIMER_OSD) {
        if (g_back) OsdTick(g_inst, g_cfg, *g_back);
        return 0;
      }
      if (w == TIMER_TICK) {
        OverlayTick(g_inst, g_cfg, *g_back);
        // Smart game mode: when a game the detector is sure about owns the
        // screen, game mode comes on by itself. It only ever engages for a
        // foreground process that is really presenting frames, never for a
        // background app, and an automatic engagement only slows other apps
        // (it never cuts them off), so a wrong guess cannot cost the line.
        // Ctrl+Alt+G still turns it off.
        if (g_back && g_cfg.autoGameMode && g_cfg.gameMode && !g_back->engaged()) {
          static DWORD lastTry = 0;
          DWORD nowTick = GetTickCount();
          if (lastTry == 0 || nowTick - lastTry > 4000) {
            std::string d = g_back->detectedGame();
            if (!d.empty() && g_back->detectedForeground()) {
              lastTry = nowTick;
              g_back->engage(d, true);
            }
          }
        }
        // A mode on means the app does not touch the network of its own accord,
        // so the country list stops refreshing until it is off.
        relays::SetPaused(g_cfg.saverOn || g_cfg.lightMode || (g_back && g_back->chokeOn()));
        if (g_back) WriteStatus(g_cfg, *g_back, true);
        if (g_back) ShowQuotaEvents();
        if (g_cfg.dirty && g_back) g_back->saveConfig(g_cfg);
      }
      return 0;
    case WM_UPDATE_QUIT:
      // A verified update is on its way in: save what the user changed and get
      // out of the way so the installer can replace this executable.
      if (g_back) g_back->saveConfig(g_cfg);
      PostQuitMessage(0);
      return 0;
    case WM_ENDSESSION:
      if (w && g_back) g_back->saveConfig(g_cfg);
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
static std::filesystem::path DataDir() {
  PWSTR p = nullptr;
  std::filesystem::path dir = L".";
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) {
    dir = std::filesystem::path(p) / L"FlowLock";
    CoTaskMemFree(p);
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir;
}

static DoctorTarget MkT(int sent = 0, int lost = 0, double avg = 0, double jit = 0, double mx = 0) {
  DoctorTarget t;
  t.sent = sent; t.lost = lost; t.avg = avg; t.jitter = jit; t.maxMs = mx;
  return t;
}

// CI check of the verdict logic: synthetic measurements in, expected verdict out.
static int SelfTestDoctor() {
  struct C { const char* name; DoctorInput in; Verdict want; };
  auto mk = [](bool gwOk, bool wifi, DoctorTarget gw, DoctorTarget a, DoctorTarget b) {
    DoctorInput i; i.haveGateway = gwOk; i.wifi = wifi; i.gw = gw; i.net[0] = a; i.net[1] = b; return i;
  };
  DoctorTarget clean = MkT(90, 0, 4, 1, 9), cleanNet = MkT(90, 0, 25, 3, 40);
  DoctorTarget lossy = MkT(90, 6, 30, 8, 90), lossyGw = MkT(90, 5, 6, 3, 30);
  DoctorTarget dead = MkT(90, 90, 0, 0, 0);
  C cases[] = {
    {"healthy", mk(true, false, clean, cleanNet, cleanNet), Verdict::Healthy},
    {"too-short", mk(true, false, MkT(5, 0, 4, 1, 9), MkT(5, 0, 25, 3, 40), MkT(5, 0, 25, 3, 40)), Verdict::TooShort},
    {"router-or-isp", mk(true, false, clean, lossy, lossy), Verdict::RouterOrIsp},
    {"one-route", mk(true, false, clean, lossy, cleanNet), Verdict::OneRoute},
    {"wifi-local", mk(true, true, lossyGw, lossy, lossy), Verdict::LocalWifi},
    {"wired-local", mk(true, false, lossyGw, cleanNet, cleanNet), Verdict::LocalWired},
    {"no-replies", mk(true, false, clean, dead, dead), Verdict::NoReplies},
    {"no-replies-few-samples", mk(true, false, dead, MkT(16, 16, 0, 0, 0), MkT(16, 16, 0, 0, 0)), Verdict::NoReplies},
    {"spikes", mk(true, false, clean, MkT(90, 0, 30, 35, 200), cleanNet), Verdict::Spikes},
    {"no-gateway-healthy", mk(false, false, MkT(), cleanNet, cleanNet), Verdict::Healthy},
    {"no-gateway-router-or-isp", mk(false, false, MkT(), lossy, lossy), Verdict::RouterOrIsp},
  };
  int fails = 0;
  std::ofstream f(DataDir() / L"doctor-selftest.txt", std::ios::trunc);
  for (auto& c : cases) {
    Verdict got = Judge(c.in);
    bool ok = got == c.want;
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << c.name << " want=" << VerdictKey(c.want) << " got=" << VerdictKey(got) << "\n";
  }
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}

// Light mode check without touching real traffic: one firewall rule and one QoS
// policy are created, counted from Windows itself, then removed.
static int SelfTestLight() {
  LightRules lr;
  std::string err;
  std::ofstream f(DataDir() / L"light-selftest.txt", std::ios::trunc);
  if (!lr.open(err)) {
    f << "FAIL open " << err << "\nRESULT FAIL\n";
    return 1;
  }
  lr.purgeAll();
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& detail) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << detail << "\n";
  };
  check("purge-clean", lr.countRules() == 0, "rules=" + std::to_string(lr.countRules()));
  std::string target = "c:\\flowlock-test\\notepad.exe";
  std::set<std::string> one{target};
  lr.setBlocked(one, err);
  // Two rules per blocked app now: one outbound and one inbound, so the toggle
  // means the same thing in light mode as it does through the driver.
  check("firewall-rule-added", lr.countRules() == 2, "rules=" + std::to_string(lr.countRules()) + " " + err);
  lr.setBlocked({}, err);
  check("firewall-rule-removed", lr.countRules() == 0, "rules=" + std::to_string(lr.countRules()) + " " + err);
  std::map<std::string, long long> up{{target, 512 * 1024}};
  lr.setThrottled(up, err);
  check("qos-policy-added", lr.countQos() == 1, "qos=" + std::to_string(lr.countQos()) + " " + err);
  lr.setThrottled({}, err);
  check("qos-policy-removed", lr.countQos() == 0, "qos=" + std::to_string(lr.countQos()) + " " + err);
  lr.purgeAll();
  lr.close();
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}

static int RunDoctorHeadless(int seconds) {
  Doctor d;
  d.start(seconds);
  while (d.running()) Sleep(200);
  DoctorSnapshot s = d.snapshot();
  std::ofstream f(DataDir() / L"doctor-result.json", std::ios::trunc);
  f << DoctorJson(s);
  return 0;
}

// CI check of the tunnel mask: the relay's own packets are recognised, apps' are not.
static int SelfTestTunnelMask() {
  std::ofstream f(DataDir() / L"tunnelmask-selftest.txt", std::ios::trunc);
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
  };
  const uint32_t relay = (203u << 24) | (0u << 16) | (113u << 8) | 7u;
  const uint32_t lan = (192u << 24) | (168u << 16) | (1u << 8) | 20u;
  const uint32_t site = (1u << 24) | (1u << 16) | (1u << 8) | 1u;
  tunnelmask::Clear();
  check("no-tunnel-nothing-masked", !tunnelmask::IsOuter(lan, relay), "relay unset");
  check("parse-good", tunnelmask::ParseV4("203.0.113.7") == relay, "203.0.113.7");
  check("parse-rejects-name", tunnelmask::ParseV4("public-vpn-136") == 0, "host label");
  check("parse-rejects-range", tunnelmask::ParseV4("300.1.1.1") == 0, "300.1.1.1");
  check("parse-rejects-short", tunnelmask::ParseV4("1.2.3") == 0, "1.2.3");
  tunnelmask::Set("203.0.113.7");
  check("to-relay-masked", tunnelmask::IsOuter(lan, relay), "outbound copy");
  check("from-relay-masked", tunnelmask::IsOuter(relay, lan), "inbound copy");
  check("app-traffic-not-masked", !tunnelmask::IsOuter(lan, site) && !tunnelmask::IsOuter(site, lan), "lan<->site");
  tunnelmask::Clear();
  check("cleared-after-stop", !tunnelmask::IsOuter(lan, relay), "relay cleared");
  return fails ? 1 : 0;
}

#ifdef FLOWLOCK_WEB_UI
// --webui-feed-selftest: the frame the page reads, checked against the engine
// that produced it, and the Block/Unblock rule round-tripped through the saved
// config. No window, no driver, no desktop: it proves the wiring, not pixels.
static int SelfTestWebUiFeed() {
  int fails = 0;
  std::string report;
  auto line = [&](bool ok, const std::string& what, const std::string& detail) {
    report += std::string(ok ? "PASS " : "FAIL ") + what + (detail.empty() ? "" : "  (" + detail + ")") + "\n";
    if (!ok) fails++;
  };

  Config cfg;
  cfg.load();
  Engine eng(cfg);
  std::string err;
  const bool started = eng.startLight(err);
  line(started, "the engine starts in light mode", started ? "" : err);
  Backend back(&eng);

  auto frameOf = [&]() {
    return nlohmann::json::parse(BuildLiveFrameJson(back), nullptr, false);
  };

  Sleep(1200);
  const auto a = frameOf();
  line(!a.is_discarded(), "the frame parses as JSON", "");
  if (!a.is_discarded()) {
    const std::string ver = a["engine"].value("version", std::string());
    line(ver == FLOWLOCK_VERSION, "engine.version is this binary's own version",
         ver + " against " + FLOWLOCK_VERSION);
    line(a["engine"].value("uptimeSec", -1) >= 0, "engine.uptimeSec is a number the process reports",
         std::to_string(a["engine"].value("uptimeSec", -1)));
    line(a.contains("apps") && a["apps"].is_array(), "the app list is present", "");
    line(a["ping"].contains("ms") && a["ping"]["ms"].is_number(), "ping.ms is a number", "");
    line(a["ping"].contains("jitterMs") && a["ping"].contains("lossPct") && a["ping"].contains("baselineMs"),
         "jitter, loss and baseline are all present", "");
  }
  const int up1 = a.is_discarded() ? -1 : a["engine"].value("uptimeSec", -1);
  Sleep(1300);
  const auto b = frameOf();
  const int up2 = b.is_discarded() ? -1 : b["engine"].value("uptimeSec", -1);
  line(up1 >= 0 && up2 > up1, "uptime grows between two frames",
       std::to_string(up1) + " then " + std::to_string(up2));

  // Block, read the flag back, save, reload; then unblock and do it again. A
  // flag that sets but will not clear is a program the person cannot get back.
  const std::string exe = "flowlock-selftest.exe";
  back.setAppRule(exe, true);
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    line(cfg.rules.count(exe) > 0 && cfg.rules[exe].block, "block reaches the config", "");
  }
  cfg.save();
  {
    Config reread;
    reread.load();
    std::lock_guard<std::mutex> lk(reread.m);
    line(reread.rules.count(exe) > 0 && reread.rules[exe].block, "block survives a save and a reload", "");
  }
  back.setAppRule(exe, false);
  cfg.save();
  {
    Config reread;
    reread.load();
    std::lock_guard<std::mutex> lk(reread.m);
    line(reread.rules.count(exe) == 0 || !reread.rules[exe].block, "unblock survives a save and a reload", "");
  }

  eng.stop();
  std::ofstream f(DataDir() / L"webui-feed-selftest.txt", std::ios::trunc);
  f << report;
  f.close();
  printf("%s", report.c_str());
  return fails ? 1 : 0;
}

// --webui-settings-selftest: every switch the page drives, sent through the
// host's own command path and read back from the settings the engine enforces.
// A limit, a quota and a removal are the ones that matter: the value has to
// come back equal to the one set, and a removed quota has to be gone.
static int SelfTestWebUiSettings() {
  int fails = 0;
  std::string report;
  auto line = [&](bool ok, const std::string& what, const std::string& detail) {
    report += std::string(ok ? "PASS " : "FAIL ") + what + (detail.empty() ? "" : "  (" + detail + ")") + "\n";
    if (!ok) fails++;
  };

  Config cfg;
  cfg.load();
  Engine eng(cfg);
  std::string err;
  const bool started = eng.startLight(err);
  line(started, "the engine starts in light mode", started ? "" : err);
  Backend back(&eng);

  auto send = [&](const std::string& json) {
    return nlohmann::json::parse(RunCommandJson(back, json), nullptr, false);
  };
  auto now = [&]() { return SettingsJson(back); };
  const std::string exe = "flowlock-selftest.exe";

  // A per-program ceiling: the value has to read back equal to the one set, and
  // it has to be in the file the engine loads on the next launch.
  {
    const auto ack = send(R"({"id":"s1","cmd":"app.limit","exe":"flowlock-selftest.exe","downKB":512,"upKB":128})");
    line(!ack.is_discarded() && ack.value("ok", false), "app.limit is taken by the host",
         ack.is_discarded() ? "no answer" : ack.value("error", std::string()));
    const auto s = now();
    const auto& r = s["rules"];
    const bool there = r.contains(exe) && r[exe].value("downKB", -1) == 512 && r[exe].value("upKB", -1) == 128;
    line(there, "the limit reads back as the value that was set",
         there ? "" : (r.contains(exe) ? r[exe].dump() : std::string("no rule")));
    cfg.save();
    Config reread;
    reread.load();
    std::lock_guard<std::mutex> lk(reread.m);
    const auto it = reread.rules.find(exe);
    line(it != reread.rules.end() && it->second.downKB == 512 && it->second.upKB == 128,
         "the limit survives a save and a reload", "");
  }

  // A priority level, and the master switch that makes levels act.
  {
    const auto ack = send(R"({"id":"s2","cmd":"app.priority","exe":"flowlock-selftest.exe","level":3})");
    const auto s = now();
    line(!ack.is_discarded() && ack.value("ok", false) && s["prio"]["levels"].value(exe, -1) == 3,
         "a priority level reads back as set", s["prio"]["levels"].dump());
    const auto on = send(R"({"id":"s3","cmd":"prio.on"})");
    line(!on.is_discarded() && on.value("ok", false) && now()["prio"].value("on", false),
         "priority shaping turns on and reads back on", "");
  }

  // A quota: added with a limit in bytes, topped up, then removed. The removal
  // is the one that has to leave nothing behind.
  std::string qid;
  {
    const auto ack = send(R"({"id":"s4","cmd":"quota.add","app":"*","limitMB":100,"action":2,"period":2})");
    // The answer's own id is the command's; the quota's id is in the state it
    // reports, which is where the page reads it from too.
    qid = (ack.is_discarded() || !ack.contains("state")) ? std::string()
                                                         : ack["state"].value("id", std::string());
    bool found = false;
    uint64_t limit = 0;
    // A named copy: iterating now()["quotas"] binds a reference into a
    // temporary that dies at the end of the range expression, which is a loop
    // over nothing and a check that passes without reading anything.
    const auto settings = now();
    for (const auto& q : settings["quotas"]) {
      if (q.value("id", std::string()) != qid) continue;
      found = true;
      limit = q.value("limitBytes", (uint64_t)0);
    }
    const uint64_t want = 100ull * 1024ull * 1024ull;
    // The whole list, so a failure names what is actually there instead of
    // leaving the next run to guess.
    line(true, "diagnostic: the quotas the settings carry", now()["quotas"].dump());
    line(!qid.empty() && found && limit == want, "a quota is added and reads back its own limit",
         qid + " found=" + std::to_string((int)found) + " limit=" + std::to_string(limit) +
             " want=" + std::to_string(want));
  }
  {
    const auto ack = send("{\"id\":\"s5\",\"cmd\":\"quota.topup\",\"id\":\"" + qid + "\",\"mb\":1024}");
    uint64_t extra = 0;
    const auto settings = now();
    for (const auto& q : settings["quotas"]) {
      if (q.value("id", std::string()) == qid) extra = q.value("extraBytes", (uint64_t)0);
    }
    const uint64_t want = 1024ull * 1024ull * 1024ull;
    line(!ack.is_discarded() && ack.value("ok", false) && extra == want,
         "a top-up reads back on the quota it was bought for", std::to_string(extra));
  }
  {
    const auto ack = send("{\"id\":\"s6\",\"cmd\":\"quota.remove\",\"id\":\"" + qid + "\"}");
    bool still = false;
    const auto settings = now();
    for (const auto& q : settings["quotas"]) {
      if (q.value("id", std::string()) == qid) still = true;
    }
    line(!ack.is_discarded() && ack.value("ok", false) && !still,
         "a removed quota is gone from the settings the engine enforces", still ? "still listed" : "");
    cfg.save();
    Config reread;
    reread.load();
    std::lock_guard<std::mutex> lk(reread.m);
    bool inFile = false;
    for (const auto& d : reread.quotas) {
      if (d.id == qid) inFile = true;
    }
    line(!inFile, "the removed quota is gone from the saved file too", inFile ? "still in the file" : "");
  }

  // Save Mode, the guard and the OSD: switches whose state the frame carries.
  {
    const auto ack = send(R"({"id":"s7","cmd":"saver.on","mode":1,"slowKB":32})");
    const auto s = now();
    line(!ack.is_discarded() && ack.value("ok", false) && s["saver"].value("on", false) &&
             s["saver"].value("mode", -1) == 1 && s["saver"].value("slowKB", -1) == 32,
         "Save Mode turns on in the mode that was asked for", s["saver"].dump());
    const auto off = send(R"({"id":"s8","cmd":"saver.off"})");
    line(!off.is_discarded() && off.value("ok", false) && !now()["saver"].value("on", true),
         "Save Mode turns off again", "");
  }
  {
    const auto ack = send(R"({"id":"s9","cmd":"guard.on"})");
    line(!ack.is_discarded() && ack.value("ok", false) && now()["guard"].value("on", false),
         "Ping Guard turns on and reads back on", "");
    const auto off = send(R"({"id":"s10","cmd":"guard.off"})");
    line(!off.is_discarded() && off.value("ok", false) && !now()["guard"].value("on", true),
         "Ping Guard turns off again", "");
  }
  {
    const auto ack = send(R"({"id":"s11","cmd":"osd.on","mask":9,"corner":2})");
    const auto s = now();
    line(!ack.is_discarded() && ack.value("ok", false) && s["osd"].value("on", false) &&
             s["osd"].value("mask", -1) == 9 && s["osd"].value("corner", -1) == 2,
         "the overlay switch carries its readings and its corner", s["osd"].dump());
  }
  {
    const auto ack = send(R"({"id":"s12","cmd":"panic.on"})");
    line(!ack.is_discarded() && ack.value("ok", false) && back.panic(),
         "Panic Mute is taken by the engine itself", "");
    send(R"({"id":"s13","cmd":"panic.off"})");
    line(!back.panic(), "Panic Mute is off again", "");
  }

  eng.stop();
  std::ofstream f(DataDir() / L"webui-settings-selftest.txt", std::ios::trunc);
  f << report;
  f.close();
  printf("%s", report.c_str());
  return fails ? 1 : 0;
}
#endif  // FLOWLOCK_WEB_UI

// --sensors-selftest: which thermal zone, if any, is the CPU's temperature.
// Synthetic zone histories, no WMI and no hardware.
static int SelfTestSensors() {
  std::ofstream f(DataDir() / L"sensors-selftest.txt", std::ios::trunc);
  return RunSensorsTests(f);
}

// --saver-selftest: the Save Mode decision on a synthetic process table, and
// the Delivery Optimization prior state round-trip. No registry, no driver.
static int SelfTestSaver() {
  std::string report;
  const bool ok = RunSaverSelftest(report);
  std::ofstream f(DataDir() / L"saver-selftest.txt", std::ios::trunc);
  f << report;
  f.close();
  printf("%s", report.c_str());
  return ok ? 0 : 1;
}

// --saver-do-selftest: the Windows Update half against the real registry. Reads
// whatever the machine has, caps it, checks the cap landed, then puts the exact
// prior state back and checks it did. It touches one documented value and
// leaves it as it found it.
static int SelfTestSaverDo() {
  HKEY k = nullptr;
  const wchar_t* key = L"SOFTWARE\\Policies\\Microsoft\\Windows\\DeliveryOptimization";
  const wchar_t* val = L"DOMaxBackgroundDownloadBandwidth";
  auto read = [&](bool& existed, DWORD& v) {
    existed = false;
    v = 0;
    DWORD type = 0, bytes = sizeof(DWORD), data = 0;
    const LSTATUS st = RegGetValueW(HKEY_LOCAL_MACHINE, key, val, RRF_RT_REG_DWORD, &type, &data, &bytes);
    if (st == ERROR_FILE_NOT_FOUND || st == ERROR_PATH_NOT_FOUND) return true;
    if (st != ERROR_SUCCESS) return false;
    existed = true;
    v = data;
    return true;
  };
  auto write = [&](DWORD v) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) !=
        ERROR_SUCCESS)
      return false;
    const LSTATUS st = RegSetValueExW(h, val, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    RegCloseKey(h);
    return st == ERROR_SUCCESS;
  };
  auto erase = [&]() {
    const LSTATUS st = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, key, val);
    return st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND;
  };

  std::ofstream f(DataDir() / L"saver-do-selftest.txt", std::ios::trunc);
  int bad = 0;
  bool existed = false;
  DWORD before = 0;
  if (!read(existed, before)) {
    f << "SAVER-DO FAILED cannot read the value\n";
    return 1;
  }
  f << "ok   read prior: existed=" << (existed ? 1 : 0) << " value=" << before << "\n";
  if (!write(777)) {
    f << "SAVER-DO SKIPPED write refused (not elevated)\n";
    return 0;
  }
  bool e2 = false;
  DWORD v2 = 0;
  read(e2, v2);
  if (!e2 || v2 != 777) { f << "FAIL the cap did not land\n"; bad++; }
  else f << "ok   the cap landed\n";
  const bool restored = existed ? write(before) : erase();
  bool e3 = false;
  DWORD v3 = 0;
  read(e3, v3);
  if (!restored || e3 != existed || (existed && v3 != before)) {
    f << "FAIL the prior state was not put back (existed=" << (e3 ? 1 : 0) << " value=" << v3 << ")\n";
    bad++;
  } else {
    f << "ok   the prior state is back exactly\n";
  }
  f << (bad ? "SAVER-DO FAILED " : "SAVER-DO OK ") << (bad ? 1 : 0) << " failures\n";
  return bad ? 1 : 0;
}

static int SelfTestPriority() {
  std::ofstream f(DataDir() / L"prio-selftest.txt", std::ios::trunc);
  return RunPriorityTests(f);
}

// CI check of the line measurement: a real run against the speed endpoints.
static int SelfTestConn() {
  std::ofstream f(DataDir() / L"conn-selftest.txt", std::ios::trunc);
  return RunConnTests(f);
}

static int SelfTestIpc() {
  std::ofstream f(DataDir() / L"ipc-selftest.txt", std::ios::trunc);
  return RunIpcTests(f);
}

// Asks the service for its status over the pipe, the same way the window will.
// Prints the reply and exits 0 only when the service answered with ok.
static int ProbeService() {
  std::wstring err;
  std::string reply;
  nlohmann::json req{{"id", 1}, {"cmd", ipc::cmd::kStatus}};
  if (!svc::Call(req.dump(), reply, err)) {
    printf("probe: %ls\n", err.c_str());
    return 1;
  }
  printf("probe: %s\n", reply.c_str());
  auto j = nlohmann::json::parse(reply, nullptr, false);
  return (!j.is_discarded() && j.value("ok", false)) ? 0 : 1;
}

// Reads the service's config over the pipe, writes it back unchanged, and reads
// it again: the config path a window will use, proven end to end.
static int ProbeServiceConfig() {
  std::wstring err;
  auto call = [&](const nlohmann::json& req, nlohmann::json& out) {
    std::string reply;
    if (!svc::Call(req.dump(), reply, err)) {
      printf("config-probe: %ls\n", err.c_str());
      return false;
    }
    out = nlohmann::json::parse(reply, nullptr, false);
    if (out.is_discarded()) {
      printf("config-probe: reply is not JSON: %s\n", reply.c_str());
      return false;
    }
    if (!out.value("ok", false)) {
      printf("config-probe: refused: %s\n", reply.c_str());
      return false;
    }
    return true;
  };

  nlohmann::json first;
  if (!call({{"id", 1}, {"cmd", ipc::cmd::kGetConfig}}, first)) return 1;
  std::string cfgText = first.value("config", std::string());
  if (cfgText.size() < 10) {
    printf("config-probe: the service returned no config\n");
    return 1;
  }
  printf("config-probe: got %zu bytes of config\n", cfgText.size());

  // Write the same text back: this exercises the write path without changing
  // anything the person running it would notice.
  nlohmann::json setOut;
  if (!call({{"id", 2}, {"cmd", ipc::cmd::kSetConfig}, {"args", {{"config", cfgText}}}}, setOut)) return 1;

  nlohmann::json second;
  if (!call({{"id", 3}, {"cmd", ipc::cmd::kGetConfig}}, second)) return 1;
  std::string back = second.value("config", std::string());
  printf("config-probe: read back %zu bytes, identical=%d\n", back.size(), (int)(back == cfgText));
  return back == cfgText ? 0 : 1;
}

// The settings the tabs will edit have to survive a save and a reload. This
// exists because one of them did not: a filter's local port was written and
// never read back, so it silently became "any port" on the next start.
static int ConfigRoundTrip() {
  auto path = DataDir() / L"config.json";
  std::string original;
  bool hadFile = std::filesystem::exists(path);
  if (hadFile) {
    std::ifstream f(path, std::ios::binary);
    original.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  }
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    printf("%s %s %s\n", ok ? "PASS" : "FAIL", n, d.c_str());
  };
  {
    Config c1;
    {
      std::lock_guard<std::mutex> lk(c1.m);
      c1.prio.clear();
      c1.prio["chrome.exe"] = 3;
      c1.prioOn = true;
      c1.quotas.clear();
      quota::Def q;
      q.id = "rt-quota";
      q.app = "steam.exe";
      q.limitBytes = 500ull * 1024 * 1024;
      q.dir = 0;
      q.period = 2;
      q.resetDay = 5;
      q.resetHour = 7;
      q.action = 1;
      q.throttleBps = 128ull * 1024;
      q.enabled = true;
      q.extraBytes = 50ull * 1024 * 1024;
      c1.quotas.push_back(q);
      c1.connRules.clear();
      connlimit::Rule r;
      r.app = "game.exe";
      r.remoteV4 = connlimit::ParseV4("192.168.0.0");
      r.prefixBits = 16;
      r.remotePort = 443;
      r.localPort = 6881;
      r.proto = 6;
      r.downBps = 100ull * 1024;
      r.upBps = 20ull * 1024;
      r.block = false;
      r.enabled = true;
      c1.connRules.push_back(r);
      // Save Mode: the switch is written as on and must come back off, because
      // a limiter that outlives the window it was switched on from is exactly
      // what this mode is not allowed to be. The rest of its settings survive.
      c1.saverOn = true;
      c1.saverSlowKB = 96;
      c1.saverLevel = 2;
      c1.saverApp = "obs64.exe";
      c1.saverKeep = {"discord.exe", "steam.exe"};
      c1.saverMode = 1;
      c1.chokeKeep = {"obs64.exe"};
      c1.doPrior = "v:512";
    }
    c1.save();
    Config c2;
    c2.load();
    std::lock_guard<std::mutex> lk(c2.m);
    check("prio-survives", c2.prioOn && c2.prio.count("chrome.exe") && c2.prio["chrome.exe"] == 3, "Low");
    check("quota-count", c2.quotas.size() == 1, std::to_string(c2.quotas.size()));
    if (c2.quotas.size() == 1) {
      const quota::Def& d = c2.quotas[0];
      check("quota-fields", d.id == "rt-quota" && d.app == "steam.exe" && d.limitBytes == 500ull * 1024 * 1024 &&
                                d.period == 2 && d.resetDay == 5 && d.resetHour == 7 && d.action == 1 &&
                                d.throttleBps == 128ull * 1024 && d.enabled,
            "limit, period, day, hour, action, throttle");
      check("quota-topup-survives", d.extraBytes == 50ull * 1024 * 1024, "extra 50 MB");
    }
    check("rule-count", c2.connRules.size() == 1, std::to_string(c2.connRules.size()));
    if (c2.connRules.size() == 1) {
      const connlimit::Rule& r = c2.connRules[0];
      check("rule-address", r.app == "game.exe" && r.remoteV4 == connlimit::ParseV4("192.168.0.0") && r.prefixBits == 16,
            "192.168.0.0/16");
      check("rule-ports", r.remotePort == 443 && r.localPort == 6881, "443 from 6881");
      check("rule-proto-rate", r.proto == 6 && r.downBps == 100ull * 1024 && r.upBps == 20ull * 1024, "tcp, 100/20");
    }
    check("saver-starts-off", !c2.saverOn, "written on, read back off");
    check("saver-slow-survives", c2.saverSlowKB == 96, std::to_string(c2.saverSlowKB));
    check("saver-level-survives", c2.saverLevel == 2, std::to_string(c2.saverLevel));
    check("saver-app-survives", c2.saverApp == "obs64.exe", c2.saverApp);
    check("saver-keep-survives", c2.saverKeep.size() == 2 && c2.saverKeep[0] == "discord.exe" &&
                                     c2.saverKeep[1] == "steam.exe",
          std::to_string(c2.saverKeep.size()) + " apps");
    check("saver-do-marker-survives", c2.doPrior == "v:512", c2.doPrior);
    check("saver-mode-survives", c2.saverMode == 1, std::to_string(c2.saverMode));
    check("choke-keep-survives", c2.chokeKeep.size() == 1 && c2.chokeKeep[0] == "obs64.exe",
          std::to_string(c2.chokeKeep.size()) + " apps");
  }
  // Put the machine's own settings back, whatever happened above.
  if (hadFile) {
    std::ofstream f(path, std::ios::trunc | std::ios::binary);
    if (f) f << original;
  } else {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
  return fails ? 1 : 0;
}

static int SelfTestStats() {
  std::ofstream f(DataDir() / L"stats-selftest.txt", std::ios::trunc);
  return RunStatsTests(f);
}

// --matchping-selftest: the rule that decides which flow is the match server,
// with no packets, no clock and no network.
static int SelfTestMatchPing() {
  std::ofstream f(DataDir() / L"matchping-selftest.txt", std::ios::trunc);
  return RunMatchPingTests(f);
}

// Export what the app has recorded: the daily history as one CSV, and every
// connection decision as another, into the folder the user picks.
static int ExportStats(const std::wstring& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  stats::History h;
  {
    std::ifstream f(DataDir() / L"stats.txt");
    if (f) {
      std::string t((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      h.load(t);
    }
  }
  {
    std::ofstream out(std::filesystem::path(dir) / L"flowlock-history.csv", std::ios::trunc);
    if (!out) return 2;
    out << h.csv();
  }
  {
    std::ofstream out(std::filesystem::path(dir) / L"flowlock-connections.csv", std::ios::trunc);
    if (!out) return 2;
    out << "\xEF\xBB\xBF" << "time,app,remote,remote_port,protocol,verdict,rule\n";
    std::vector<std::filesystem::path> logs;
    for (auto& e : std::filesystem::directory_iterator(DataDir(), ec)) {
      std::wstring n = e.path().filename().wstring();
      if (n.rfind(L"conn-log-", 0) == 0 && e.path().extension() == L".txt") logs.push_back(e.path());
    }
    std::sort(logs.begin(), logs.end());
    for (auto& p : logs) {
      std::ifstream in(p);
      std::string line;
      while (std::getline(in, line)) {
        stats::Entry en;
        if (!stats::ParseEntry(line, &en)) continue;
        time_t tt = (time_t)en.ts;
        struct tm tmv {};
        localtime_s(&tmv, &tt);
        char when[32];
        snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d:%02d", tmv.tm_year + 1900, tmv.tm_mon + 1,
                 tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        out << when << "," << stats::CsvCell(en.app) << "," << stats::CsvCell(en.remote) << ","
            << en.remotePort << "," << (en.proto == 6 ? "tcp" : en.proto == 17 ? "udp" : "other") << ","
            << stats::VerdictName(en.verdict) << "," << stats::CsvCell(en.rule) << "\n";
      }
    }
  }
  return 0;
}

static int SelfTestQuota() {
  std::ofstream f(DataDir() / L"quota-selftest.txt", std::ios::trunc);
  return RunQuotaTests(f);
}

static int SelfTestLineMeasure() {
  std::ofstream f(DataDir() / L"linemeasure-selftest.txt", std::ios::trunc);
  linebw::Result r = linebw::Measure(5);
  f << "MEASURE ok=" << r.ok << " downKBs=" << (long long)(r.downBps / 1024) << " upKBs=" << (long long)(r.upBps / 1024) << "\n";
  return r.ok ? 0 : 1;
}

// CI check of Ping Guard's decisions: synthetic probes in, expected state out.
// The guard's logic has no Windows calls, so this runs anywhere.
static int SelfTestPingGuard() {
  std::ofstream f(DataDir() / L"ping-selftest.txt", std::ios::trunc);
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
  };
  auto feed = [](PingGuard& g, double ms, int n, bool busy) {
    g.setBusy(busy);
    for (int i = 0; i < n; i++) g.add(ms);
  };
  auto st = [](const PingGuard& g) { return std::to_string((int)g.state()); };

  {
    PingGuard g;
    feed(g, 20, 20, true);
    check("steady-line-idle", g.state() == GuardState::Idle, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 20, true);
    feed(g, 250, 1, true);
    feed(g, 20, 4, true);
    check("one-blip-no-action", g.state() == GuardState::Idle, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 20, true);
    feed(g, 120, 5, true);
    check("sustained-rise-clamps", g.state() == GuardState::Clamping, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 20, true);
    g.add(20);
    g.add(-1);
    g.add(-1);
    g.add(20);
    check("loss-clamps", g.state() == GuardState::Clamping, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 20, true);
    feed(g, 120, 5, true);
    feed(g, 20, 8, true);
    check("releases-when-clean", g.state() == GuardState::Idle, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 20, true);
    feed(g, 120, 5, true);
    feed(g, 120, 10, false);
    check("nothing-sending-says-line", g.state() == GuardState::LineAtFault, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 20, true);
    feed(g, 120, 60, true);
    check("bad-period-not-new-normal", g.normalMs() <= 40, "normal=" + std::to_string((int)g.normalMs()));
  }
  {
    PingGuard g;
    feed(g, 300, 4, true);
    check("cold-start-no-action", g.state() == GuardState::Idle, "state=" + st(g));
  }
  {
    PingGuard g;
    feed(g, 20, 8, true);
    g.add(-1);
    g.add(40);
    check("loss-and-jitter-reported", g.lossPct() > 5 && g.lossPct() < 15 && g.jitterMs() > 1,
          "loss=" + std::to_string((int)g.lossPct()) + " jitter=" + std::to_string((int)g.jitterMs()));
  }
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}
}  // namespace

namespace updater {

void StartCheck(bool manual) {
  std::thread([manual]() {
    {
      std::lock_guard<std::mutex> lk(g_flowMutex);
      if (g_busy) return;
      g_busy = true;
    }
    RunUpdate(manual);
    std::lock_guard<std::mutex> lk(g_flowMutex);
    g_busy = false;
  }).detach();
}

void StartInstall() {
  std::thread([]() {
    {
      std::lock_guard<std::mutex> lk(g_flowMutex);
      if (g_busy) return;
      g_busy = true;
    }
    InstallNow();
    std::lock_guard<std::mutex> lk(g_flowMutex);
    g_busy = false;
  }).detach();
}

}  // namespace updater

// --vf-selftest: proves the Voice Fix download path end to end on CI:
// finds the OFFICIAL TalkU release on GitHub, downloads it, and checks the
// file against the sha256 digest GitHub publishes. Installs nothing.
// --ovpn-config-selftest: a relay's published configuration is checked before a
// byte of it is used. Every directive that could make the bundled client run a
// program has to be refused by name, and a config shaped like a real VPNGate one
// has to be accepted, so the guard cannot quietly start refusing the world.
static int SelfTestOvpnConfig() {
  std::ofstream f(DataDir() / L"ovpn-config-selftest.txt", std::ios::trunc);
  int fails = 0;
  auto run = [&](const char* name, const std::string& raw, bool wantAccept,
                 const std::string& wantWhy) {
    std::string out, why;
    const bool accepted = ovpn::FilterConfig(raw, out, why);
    const bool pass = accepted == wantAccept && (wantAccept || why == wantWhy);
    if (!pass) fails++;
    f << (pass ? "PASS " : "FAIL ") << name << " accepted=" << (accepted ? 1 : 0)
      << " want=" << (wantAccept ? "accepted" : wantWhy) << " got="
      << (why.empty() ? std::string("accepted") : why) << "\n";
  };
  const std::string head = "client\ndev tun\nproto udp\nremote 1.2.3.4 1194\n";
  const std::string tail = "resolv-retry infinite\nnobind\npersist-key\npersist-tun\ncipher AES-128-CBC\n"
                           "auth SHA1\nverb 3\nreneg-sec 0\n";
  run("vpngate-shaped", head + tail, true, "");
  run("inline-cert-block",
      head + "<ca>\n-----BEGIN CERTIFICATE-----\nMIIB\n-----END CERTIFICATE-----\n</ca>\n" + tail, true, "");
  run("plugin", head + "plugin C:\\\\evil.dll\n" + tail, false, "refused:plugin");
  run("up", head + "up \"C:\\\\Windows\\\\System32\\\\cmd.exe /c calc\"\n" + tail, false, "refused:up");
  run("down", head + "down script.bat\n" + tail, false, "refused:down");
  run("up-restart", head + "up-restart\n" + tail, false, "refused:up-restart");
  run("down-pre", head + "down-pre\n" + tail, false, "refused:down-pre");
  run("ipchange", head + "ipchange script.bat\n" + tail, false, "refused:ipchange");
  run("script-security", head + "script-security 3\n" + tail, false, "refused:script-security");
  run("client-connect", head + "client-connect script.bat\n" + tail, false, "refused:client-connect");
  run("daemon", head + "daemon\n" + tail, false, "refused:daemon");
  run("writepid", head + "writepid pid.txt\n" + tail, false, "refused:writepid");
  run("unknown-directive", head + "frobnicate 1\n" + tail, false, "unknown:frobnicate");
  run("unknown-block", head + "<connection>\nremote 5.6.7.8 443\n</connection>\n" + tail, false,
      "block:connection");
  run("unclosed-block", head + "<ca>\nMIIB\n" + tail, false, "block-unclosed:ca");
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}

static int SelfTestVoiceFix() {
  std::ofstream f(DataDir() / L"vf-selftest.txt", std::ios::trunc);
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
  };
  TalkURelease rel;
  std::string err;
  bool ok = FetchTalkURelease(rel, err);
  check("vf-release", ok && !rel.tag.empty(), ok ? (rel.tag + " from official repo") : err);
  if (ok) {
    std::atomic<uint64_t> got{0}, total{0};
    std::wstring out = TalkUDownloadPath();
    bool dl = DownloadTalkU(rel, out, &got, &total, err);
    check("vf-download", dl && got.load() > 1000000,
          dl ? (std::to_string(got.load()) + " bytes") : err);
    if (dl) {
      std::string hex;
      bool h = Sha256FileHex(out, hex, err);
      check("vf-hash", h && hex == rel.sha256,
            h ? (hex == rel.sha256 ? "matches GitHub's published digest" : "MISMATCH") : err);
      DeleteFileW(out.c_str());
    }
  }
  TalkUInfo tu = DetectTalkU();
  f << "INFO vf-detect installed=" << (tu.installed ? "true" : "false") << "\n";
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}

// --vpn-connect-test=<CC>: the whole path on a real machine, in order. Loads
// the live list, connects through the chosen country, proves traffic leaves from
// the relay, then hangs the tunnel up behind the app's back and checks that the
// watchdog notices and the normal connection comes back. Stops the tunnel and
// checks the internet again. Leaves no VPN entry connected.
static int SelfTestVpnConnect(std::string code) {
  std::ofstream f(DataDir() / L"vpn-connect.txt", std::ios::trunc);
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
    f.flush();
  };
  if (code.empty()) code = "JP";
  const std::string before = netguard::PublicIp();
  check("internet-before", !before.empty(), before.empty() ? "no internet at start" : before);
  relays::RefreshNow();
  const relays::Snapshot list = relays::Current();
  f << "INFO list relays=" << list.relays << " countries=" << list.countries.size()
    << " stale=" << (list.stale ? "true" : "false") << "\n";
  f << "INFO list-host " << (relays::LastHost().empty() ? "none" : relays::LastHost())
    << " last-error=" << (relays::LastError().empty() ? "none" : relays::LastError()) << "\n";
  check("list", list.have && !list.countries.empty(), "live list loaded");
  {
    std::string codes;
    for (const auto& c : list.countries) codes += c.code + ":" + std::to_string(c.relays) + " ";
    f << "INFO countries " << codes << "\n";
  }
  // The published list changes: a country that was there a minute ago can be
  // gone, and then the test would fail on the list rather than on the tunnel.
  // The country named on the command line is used when it is there, otherwise
  // the one with the most relays.
  {
    bool found = false;
    for (const auto& c : list.countries)
      if (c.code == code) found = true;
    if (!found) {
      int bestRelays = -1;
      std::string pick;
      for (const auto& c : list.countries)
        if (c.relays > bestRelays) {
          bestRelays = c.relays;
          pick = c.code;
        }
      if (!pick.empty()) {
        f << "INFO country " << code << " is not in this list, using " << pick << "\n";
        code = pick;
      }
    }
  }
  relays::Select(code);
  check("configured", vpn::Configured(), std::string(vpn::ProblemKey()));
  const bool started = vpn::Start(code);
  check("start", started, started ? "Start accepted" : "Start refused");
  // Four relays can be tried, and a blocked dial can take a minute each.
  for (int i = 0; i < 260; i++) {
    const vpn::State st = vpn::GetState();
    if (st == vpn::State::Connected || st == vpn::State::Error) break;
    Sleep(1000);
  }
  const vpn::State connected = vpn::GetState();
  const std::string during = netguard::PublicIp();
  f << "INFO connected state=" << (int)connected << " public-before=" << before
    << " public-during=" << during << " error=" << vpn::ErrorKey() << "\n";
  if (!tunnel::LastDetail().empty())
    f << "INFO tunnel-setup " << tunnel::LastDetail() << "\n";
  if (vpn::Mode() == "ovpn")
    f << "INFO ovpn-available=" << (ovpn::Available() ? 1 : 0) << " exe=" << ovpn::ExePath() << "\n";
  f << "INFO dispatch " << vpn::DispatchTrace() << "\n";
  if (vpn::Mode() == "ovpn") f << "INFO ovpn-log " << ovpn::LastLog() << "\n";
  f << "INFO transport " << vpn::LastTransport() << " live=" << vpn::StageTransport()
    << " mode=" << vpn::Mode() << "\n";
  check("transport-mode", vpn::Mode() == "ovpn" ? vpn::LastTransport() == "openvpn"
                                                : vpn::LastTransport() != "openvpn",
        vpn::LastTransport());
  check("connected", connected == vpn::State::Connected, std::string(vpn::ErrorKey()));
  check("leaves-from-relay", !during.empty() && during != before,
        during.empty() ? "no HTTPS through the tunnel" : during);
  check("relay-named", !vpn::RelayHost().empty(),
        vpn::RelayHost().empty() ? "connected without naming the relay" : vpn::RelayHost());
  if (connected == vpn::State::Connected) {
    // Shaping while a tunnel is up. A per-app upload limit is a Windows QoS
    // policy aimed at one program, so it must not touch the tunnel's own
    // traffic or drop the connection. Apply one, prove the tunnel is still
    // carrying traffic out of the relay, then take it away again.
    {
      LightRules lr;
      std::string lerr;
      const bool lopen = lr.open(lerr);
      std::map<std::string, long long> one{{"c:\\windows\\system32\\curl.exe", 32000}};
      const int made = lopen ? lr.setThrottled(one, lerr) : -1;
      const int held = lopen ? lr.countQos() : -1;
      f << "INFO shaping open=" << (lopen ? "true" : "false") << " made=" << made
        << " qos=" << held << " err=" << lerr << "\n";
      check("shaping-applied", lopen && made == 1 && held == 1,
            lopen ? ("qos=" + std::to_string(held)) : lerr);
      const std::string mid = netguard::PublicIp();
      check("shaping-keeps-tunnel",
            vpn::GetState() == vpn::State::Connected && !mid.empty() && mid == during,
            mid.empty() ? "no HTTPS while a limit was set" : mid);
      if (lopen) {
        lr.setThrottled({}, lerr);
        check("shaping-cleared", lr.countQos() == 0,
              "qos=" + std::to_string(lr.countQos()));
        lr.purgeAll();
        lr.close();
      }
    }
    // Hang up behind the app's back: this is the "tunnel died unasked" case, and
    // the watchdog plus the repair path have to survive it.
    tunnel::Down();
    for (int i = 0; i < 20; i++) {
      if (vpn::GetState() == vpn::State::Error) break;
      Sleep(1000);
    }
    const vpn::State dropped = vpn::GetState();
    const std::string afterDrop = netguard::PublicIp();
    f << "INFO dropped state=" << (int)dropped << " error=" << vpn::ErrorKey()
      << " public-after=" << afterDrop << "\n";
    check("drop-detected", dropped == vpn::State::Error &&
                               std::string(vpn::ErrorKey()) == "vpn_e_dropped",
          std::string(vpn::ErrorKey()));
    check("internet-after-drop", !afterDrop.empty(), afterDrop.empty() ? "no internet" : afterDrop);
  }
  vpn::Stop();
  for (int i = 0; i < 30; i++) {
    const vpn::State st = vpn::GetState();
    if (st == vpn::State::Ready || st == vpn::State::Error) break;
    Sleep(1000);
  }
  const std::string after = netguard::PublicIp();
  f << "INFO final state=" << (int)vpn::GetState() << " public-after=" << after << "\n";
  check("internet-after-stop", !after.empty(), after.empty() ? "no internet after stop" : after);
  vpn::Shutdown();
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}

// --vpn-hosts-test: asks every address the app knows about for the list, with
// this app's own HTTP client on this machine, and prints what each one did. It
// is the evidence for which hosts actually answer, which is why the mirror list
// is not taken on trust.
static int SelfTestVpnHosts() {
  std::ofstream f(DataDir() / L"vpn-hosts.txt", std::ios::trunc);
  int fails = 0;
  for (const auto& src : vpngate::Sources()) {
    std::string body;
    vpngate::Attempt a;
    const bool ok = vpngate::FetchOne(src.url, false, body, a);
    const bool csv = ok && body.find("#HostName") != std::string::npos;
    if (!csv) fails++;
    f << (csv ? "PASS " : "FAIL ") << src.url << " where=" << src.where
      << " bytes=" << a.bytes << " status=" << a.status << " err=" << a.error
      << " ms=" << a.ms << (a.why.empty() ? "" : (" why=" + a.why)) << "\n";
    f.flush();
  }
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}

// --vpn-selftest: proves the VPN tab's rules without connecting anything. The
// published list format parses (and a broken response is refused), countries and
// counts come out right, the best relay is chosen from the config itself, a
// failed refresh keeps the last good list marked stale, and a chosen country
// that loses its relay stays chosen. Nothing here opens a tunnel or touches a
// route.
static int SelfTestVpn() {
  std::ofstream f(DataDir() / L"vpn-selftest.txt", std::ios::trunc);
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
  };
  // The list: VPNGate's own shape, parsed the way the published format needs,
  // then kept and shown the way the picker promises.
  {
    const std::string cfgTcp =
        "Y2xpZW50CmRldiB0dW4KcHJvdG8gdGNwCnJlbW90ZSAyMTkuMTAwLjM3LjEgNDQzCnJlc29sdi1yZXRyeSBpbmZpbml0ZQo=";
    const std::string cfgUdp =
        "Y2xpZW50CmRldiB0dW4KcHJvdG8gdWRwCnJlbW90ZSAyMTkuMTAwLjM3LjIgMTE5NApyZXNvbHYtcmV0cnkgaW5maW5pdGUK";
    // Row 1 and 3 are Japan (one tcp on 443, one udp), row 2 is a country whose
    // long name contains a comma, which is exactly what shifts columns in a
    // naive split. Row 4 repeats row 1's IP and must be dropped.
    std::string body =
        "#HostName,IP,Score,Ping,Speed,CountryLong,CountryShort,Sessions,Uptime,TotalUsers,"
        "TotalTraffic,LogType,Operator,Message,OpenVPN_ConfigData_Base64\n";
    body += "vpn1.opengw.net,219.100.37.1,100,20,9000000,Japan,JP,10,100,1,100,2weeks,op1,hi," + cfgTcp + "\n";
    body += "vpn2.opengw.net,45.12.3.4,90,0,5000000,\"Bonaire, Sint Eustatius and Saba\",BQ,4,50,1,50,1week,op2,hi," + cfgUdp + "\n";
    body += "vpn3.opengw.net,219.100.37.2,80,0,3000000,Korea Republic of,KR,4,50,1,50,1week,op3,hi," + cfgUdp + "\n";
    body += "vpn1dup.opengw.net,219.100.37.1,100,20,9000000,Japan,JP,10,100,1,100,2weeks,op1,hi," + cfgTcp + "\n";
    body += "vpn4.opengw.net,10.0.0.9,10,10,10,Japan,JP,1,1,1,1,x,op4,hi,NOTBASE64\n";
    body += "*vpn_servers\n";
    std::vector<vpngate::Relay> list;
    const bool parsed = vpngate::Parse(body, list);
    f << "INFO relay-rows n=" << list.size() << "\n";
    check("relay-parse", parsed && list.size() == 3, "3 usable rows: comma in the long name kept, dup IP and bad config dropped");
    const std::vector<vpngate::Country> countries = vpngate::Countries(list);
    f << "INFO relay-countries n=" << countries.size() << "\n";
    check("relay-countries", countries.size() == 3, "one row per country with a relay");
    bool jp = false, kr = false;
    for (const auto& c : countries) {
      if (c.code == "JP") jp = (c.relays == 1 && c.name == "Japan");
      if (c.code == "KR") kr = (c.name == "Korea");
    }
    check("relay-names", jp && kr, "code table names the country, not the published long form");
    const vpngate::Relay* best = vpngate::Best(list, "JP");
    check("relay-best", best && best->proto == "tcp" && best->port == 443,
          "best relay has the lowest measured ping, proto and port read from its config");
    check("relay-header", !vpngate::Parse("<html>not vpngate</html>", list),
          "a response without the #HostName header is refused");
    // A list from the network must not be able to point the app at his own
    // machine or his LAN.
    {
      std::vector<vpngate::Relay> priv;
      const std::string row =
          "private-vpn,127.0.0.1,1,10,1000,JP,Japan,1,1,1,1,,,x,"
          "Y2xpZW50CmRldiB0dW4KcHJvdG8gdGNwCnJlbW90ZSAxMjcuMC4wLjEgNDQzCmNhIGNhLmNydApjZXJ0IGNlcnQuY3J0CmtleSBrZXkua2V5Cg==";
      const std::string body = "*vpn_servers\n#HostName,IP,Score,Ping,Speed,CountryLong,CountryShort\n" + row + "\n";
      const bool parsed = vpngate::Parse(body, priv);
      check("relay-private-refused", !parsed && priv.empty(),
            parsed ? ("kept " + std::to_string(priv.size()) + " private rows")
                   : "loopback row refused, nothing to dial");
      check("relay-public-check", vpngate::IsPublicIpv4("219.100.37.1") &&
                                      !vpngate::IsPublicIpv4("192.168.1.1") &&
                                      !vpngate::IsPublicIpv4("10.0.0.1") &&
                                      !vpngate::IsPublicIpv4("100.64.0.1") &&
                                      !vpngate::IsPublicIpv4("169.254.1.1"),
            "public addresses pass, LAN, loopback, CGNAT and link-local do not");
    }
    relays::DebugSet(countries, true, true);
    check("relay-stale", relays::Current().stale && relays::Current().have,
          "last good list kept and marked stale after a failed refresh");
    relays::DebugSet(countries, true, false);
    const std::string prev = relays::SelectedCode();
    relays::Select("ZZ");
    check("relay-keep", relays::SelectedCode() == "ZZ" && relays::MissingRelay(),
          "chosen country kept when it has no relay, never switched to another");
    relays::Select(prev);
    check("relay-back", prev.empty() ? relays::SelectedCode().empty()
                                     : relays::SelectedCode() == prev,
          "previous choice restored");
    std::string live;
    if (vpngate::Fetch(live)) {
      std::vector<vpngate::Relay> liveList;
      const bool ok = vpngate::Parse(live, liveList);
      const std::vector<vpngate::Country> liveCountries = vpngate::Countries(liveList);
      f << "INFO relay-live bytes=" << live.size() << " relays=" << liveList.size()
        << " countries=" << liveCountries.size() << "\n";
      for (const auto& c : liveCountries)
        f << "INFO relay-live-country " << c.code << " " << c.relays << " " << c.name << "\n";
      check("relay-live", ok && !liveCountries.empty(), "the published endpoint answers and parses");
    } else {
      f << "INFO relay-live unavailable (no network or endpoint down); the cached list is used\n";
    }

  // A failed fetch has to say why. This is the check that would have made his
  // report actionable instead of "not loaded yet". It needs no network: the
  // address cannot resolve.
  {
    std::string badBody;
    vpngate::Attempt bad;
    const bool badOk =
        vpngate::FetchOne("https://no-such-host.invalid/api/iphone/", true, badBody, bad);
    check("fetch-failure-reported", !badOk && bad.error != 0 && !bad.why.empty(),
          badOk ? "a bad address was reported as working"
                : ("error " + std::to_string(bad.error) + " " + bad.why));
    check("fetch-hosts", vpngate::Sources().size() >= 2,
          std::to_string(vpngate::Sources().size()) + " addresses, main site plus mirrors");
  }
  }

  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}


// ---- Frame counter and overlay cost probes -------------------------------
// Both present real frames through the display stack. The frame counter this
// build ships has to be proven against something that actually presents, and the
// overlay's cost has to be measured rather than asserted, so CI runs both on
// Windows. --fpsprobe is also the tool for a machine where FPS reads "--": it
// prints every event the display stack sent and what the counter made of it.
namespace {

struct FramePresenter {
  HWND hwnd = nullptr;
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  IDXGISwapChain* sc = nullptr;
  ID3D11RenderTargetView* rtv = nullptr;
  std::string driver = "none";

  static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CLOSE) return 0;
    return DefWindowProcW(h, m, w, l);
  }

  bool open(std::string& why) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FlowLockFrameProbe";
    RegisterClassExW(&wc);
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"FlowLock frame probe", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60,
                           480, 270, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
      why = "no-window";
      return false;
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL fl{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, want, 1, D3D11_SDK_VERSION, &dev,
                                   &fl, &ctx);
    driver = "hardware";
    if (FAILED(hr)) {
      hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, want, 1, D3D11_SDK_VERSION, &dev, &fl, &ctx);
      driver = "warp";
      if (FAILED(hr)) {
        why = "no-d3d11-device";
        return false;
      }
    }
    IDXGIDevice* dxdev = nullptr;
    IDXGIAdapter* ad = nullptr;
    IDXGIFactory* fac = nullptr;
    if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&dxdev))) || FAILED(dxdev->GetAdapter(&ad)) ||
        FAILED(ad->GetParent(IID_PPV_ARGS(&fac)))) {
      why = "no-dxgi-factory";
      return false;
    }
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 480;
    sd.BufferDesc.Height = 270;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    hr = fac->CreateSwapChain(dev, &sd, &sc);
    fac->Release();
    ad->Release();
    dxdev->Release();
    if (FAILED(hr)) {
      why = "no-swap-chain";
      return false;
    }
    ID3D11Texture2D* back = nullptr;
    if (SUCCEEDED(sc->GetBuffer(0, IID_PPV_ARGS(&back))) && back) {
      dev->CreateRenderTargetView(back, nullptr, &rtv);
      back->Release();
    }
    return true;
  }

  void frame(int i) {
    if (rtv) {
      const float c[4] = {(float)(i % 60) / 120.0f, 0.1f, 0.2f, 1.0f};
      ctx->ClearRenderTargetView(rtv, c);
    }
    sc->Present(0, 0);
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  void close() {
    if (rtv) rtv->Release();
    if (sc) sc->Release();
    if (ctx) ctx->Release();
    if (dev) dev->Release();
    if (hwnd) DestroyWindow(hwnd);
    rtv = nullptr;
    sc = nullptr;
    ctx = nullptr;
    dev = nullptr;
    hwnd = nullptr;
  }
};

double ProcCpuSeconds() {
  FILETIME c, e, k, u;
  if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return -1;
  auto secs = [](const FILETIME& f) {
    return (double)(((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime) / 1e7;
  };
  return secs(k) + secs(u);
}

struct Phase {
  int frames = 0;
  double fps = 0;
  double meanMs = 0, p99Ms = 0;
  double over20 = 0, over33 = 0;  // percent of intervals over a 60 Hz / 30 Hz budget
  double cpuSec = 0;
  size_t wsKb = 0;
  double osdUs = 0;
  int osdCalls = 0;
};

// One measurement window. paced=false runs as fast as the machine can present, so
// the frame rate itself carries the overlay's cost; paced=true holds 60 Hz and the
// interval spread shows a stall the way a game would feel it.
Phase RunPhase(FramePresenter& p, int frames, bool paced, Config* cfg, Backend* back, bool osd) {
  Phase ph;
  LARGE_INTEGER f, a, b;
  QueryPerformanceFrequency(&f);
  const double qpcMs = 1000.0 / (double)f.QuadPart;
  std::vector<double> iv;
  iv.reserve((size_t)frames);
  const double cpu0 = ProcCpuSeconds();
  double osdMs = 0;
  double sinceOsd = 1e9;
  LARGE_INTEGER prev;
  QueryPerformanceCounter(&prev);
  for (int i = 0; i < frames; i++) {
    if (osd && cfg && back && sinceOsd >= 1.0) {
      QueryPerformanceCounter(&a);
      OsdTick(GetModuleHandleW(nullptr), *cfg, *back);
      QueryPerformanceCounter(&b);
      osdMs += (double)(b.QuadPart - a.QuadPart) * qpcMs;
      ph.osdCalls++;
      sinceOsd = 0;
    }
    p.frame(i);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const double ms = (double)(now.QuadPart - prev.QuadPart) * qpcMs;
    prev = now;
    iv.push_back(ms);
    sinceOsd += ms / 1000.0;
    if (paced) Sleep(16);
  }
  ph.frames = (int)iv.size();
  ph.cpuSec = ProcCpuSeconds() - cpu0;
  double total = 0, over20 = 0, over33 = 0;
  for (double v : iv) {
    total += v;
    if (v > 20.0) over20 += 1;
    if (v > 33.0) over33 += 1;
  }
  if (!iv.empty()) {
    ph.meanMs = total / (double)iv.size();
    ph.over20 = 100.0 * over20 / (double)iv.size();
    ph.over33 = 100.0 * over33 / (double)iv.size();
    std::vector<double> sorted = iv;
    std::sort(sorted.begin(), sorted.end());
    ph.p99Ms = sorted[(size_t)(0.99 * (double)(sorted.size() - 1))];
  }
  if (total > 0) ph.fps = (double)iv.size() * 1000.0 / total;
  if (ph.osdCalls) ph.osdUs = osdMs * 1000.0 / (double)ph.osdCalls;
  PROCESS_MEMORY_COUNTERS pmc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) ph.wsKb = pmc.WorkingSetSize / 1024;
  return ph;
}

}  // namespace

// The self-update path, end to end against whatever feed FLOWLOCK_UPDATE_BASE
// points at: read it, download, check size, hash and signature, and prove a
// tampered hash is refused. It never runs the installer, so it is safe on CI.
int RunUpdateTest() {
  const updater::Info info = updater::Check("0.0.1");
  printf("UPDATETEST check ok=%d newer=%d version=%s size=%lld siglen=%zu err=%s\n", info.ok ? 1 : 0,
         info.newer ? 1 : 0, info.version.c_str(), info.size, info.sig.size(), info.error.c_str());
  if (!info.ok || !info.newer) return 1;
  const updater::Result r = updater::Fetch(info);
  printf("UPDATETEST fetch ok=%d path=%ls err=%s\n", r.ok ? 1 : 0, r.path.c_str(), r.error.c_str());
  if (!r.ok) return 1;
  std::string err;
  const bool good = updater::VerifyFile(r.path, info.sha256, info.sig, err);
  printf("UPDATETEST verify=%d err=%s\n", good ? 1 : 0, err.c_str());
  std::string err2;
  const bool tampered = updater::VerifyFile(r.path, std::string(64, '0'), info.sig, err2);
  printf("UPDATETEST tamper_accepted=%d err=%s\n", tampered ? 1 : 0, err2.c_str());
  bool appOk = true;
  if (info.hasApp) {
    // The same feed, the same checks, over the app-only archive: the file the
    // small update would actually download.
    const updater::Result a = updater::FetchApp(info);
    printf("UPDATETEST app-fetch ok=%d size=%lld path=%ls err=%s\n", a.ok ? 1 : 0, info.appSize,
           a.path.c_str(), a.error.c_str());
    if (!a.ok) return 1;
    std::string err3, err4;
    const bool appGood = updater::VerifyFile(a.path, info.appSha256, info.appSig, err3);
    const bool appTampered = updater::VerifyFile(a.path, std::string(64, '0'), info.appSig, err4);
    printf("UPDATETEST app-verify=%d app-tamper_accepted=%d\n", appGood ? 1 : 0, appTampered ? 1 : 0);
    appOk = appGood && !appTampered;
  }
  return (good && !tampered && appOk) ? 0 : 1;
}

namespace {

// A "--key=value" switch, quoted or not.
std::wstring ArgValue(const std::wstring& cmdLine, const std::wstring& key) {
  const size_t at = cmdLine.find(key);
  if (at == std::wstring::npos) return std::wstring();
  std::wstring v = cmdLine.substr(at + key.size());
  if (!v.empty() && v.front() == L'"') {
    v.erase(0, 1);
    const size_t close = v.find(L'"');
    if (close != std::wstring::npos) v = v.substr(0, close);
  } else {
    const size_t sp = v.find_first_of(L" \t");
    if (sp != std::wstring::npos) v = v.substr(0, sp);
  }
  return v;
}

std::string ReadAllText(const std::wstring& path) {
  std::ifstream f(std::filesystem::path(path), std::ios::binary);
  if (!f) return std::string();
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

bool WriteAllText(const std::wstring& path, const std::string& text) {
  std::ofstream f(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.write(text.data(), (std::streamsize)text.size());
  return (bool)f;
}

}  // namespace

// --probe-version=<file>: says what this build is, and exits. The updater runs
// the unpacked build with it before anything is replaced, so a truncated
// download or a zip of something else never reaches the install folder.
int RunProbeVersion(const std::wstring& cmdLine) {
  const std::wstring path = ArgValue(cmdLine, L"--probe-version=");
  char line[160];
  std::snprintf(line, sizeof line, "FLOWLOCK_PROBE version=%s build=%s\n", FLOWLOCK_VERSION, FLOWLOCK_BUILD);
  printf("%s", line);
  fflush(stdout);
  if (!path.empty()) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
      fwrite(line, 1, strlen(line), f);
      fclose(f);
    }
  }
  return 0;
}

// The small update, on a folder this test made itself: unpack, prove it starts,
// swap, keep the previous copy, refuse a build that is not a build, and put the
// old files back when a new build never comes up.
int RunAppUpdateTest(const std::wstring& cmdLine) {
  const std::wstring good = ArgValue(cmdLine, L"--app-update-selftest=");
  const std::wstring bad = ArgValue(cmdLine, L"--app-update-bad=");
  printf("APPUPD good=%ls bad=%ls\n", good.c_str(), bad.c_str());
  fflush(stdout);
  int failed = 0;
  auto check = [&](bool ok, const char* what) {
    printf("APPUPD %s=%d\n", what, ok ? 1 : 0);
    fflush(stdout);
    if (!ok) failed++;
  };
  if (good.empty()) {
    printf("APPUPD no-archive\n");
    return 1;
  }
  // The guard is started by the swap; in this test it must not start a second
  // copy of the app, and its wait is shortened to seconds.
  SetEnvironmentVariableW(L"FLOWLOCK_UPDATE_TEST", L"1");
  SetEnvironmentVariableW(L"FLOWLOCK_UPDATE_GUARD_SECS", L"10");
  wchar_t tmp[MAX_PATH] = L"";
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring root = std::wstring(tmp) + L"fl-appupdate-" + std::to_wstring(GetCurrentProcessId());
  std::error_code ec;
  std::filesystem::remove_all(std::filesystem::path(root), ec);
  const std::wstring dir = root + L"\\install";
  std::filesystem::create_directories(std::filesystem::path(dir), ec);
  check(!ec, "made-a-folder");

  // What an installed build looks like: the exe, the driver, the uninstaller.
  std::string oldExe = ReadAllText(appupdate::SelfPath());
  oldExe += "old-build";
  check(WriteAllText(dir + L"\\FlowLock.exe", oldExe), "wrote-old-build");
  check(WriteAllText(dir + L"\\WinDivert.dll", "old-dll"), "wrote-old-dll");
  check(WriteAllText(dir + L"\\unins000.exe", "uninstaller"), "wrote-uninstaller");

  std::string err;
  const bool installed = appupdate::Install(good, dir, FLOWLOCK_VERSION, L"--tray", 0, err);
  printf("APPUPD install ok=%d err=%s\n", installed ? 1 : 0, err.c_str());
  check(installed, "install-good");
  check(ReadAllText(dir + L"\\FlowLock.exe") == ReadAllText(appupdate::SelfPath()), "new-exe-in-place");
  check(ReadAllText(dir + L"\\FlowLock.exe.fl-old") == oldExe, "previous-copy-kept");
  check(ReadAllText(dir + L"\\unins000.exe") == "uninstaller", "uninstaller-untouched");
  check(ReadAllText(appupdate::StateDir() + L"\\pending.json").find(FLOWLOCK_VERSION) != std::string::npos,
        "pending-recorded");
  // The new build coming up is what lets the previous copy go.
  appupdate::FinishAfterLoad(dir);
  bool swept = false;
  for (int i = 0; i < 40 && !swept; i++) {
    Sleep(250);
    swept = GetFileAttributesW((dir + L"\\FlowLock.exe.fl-old").c_str()) == INVALID_FILE_ATTRIBUTES;
  }
  check(swept, "previous-copy-swept");
  check(GetFileAttributesW((appupdate::StateDir() + L"\\pending.json").c_str()) == INVALID_FILE_ATTRIBUTES,
        "pending-cleared");
  DeleteFileW((appupdate::StateDir() + L"\\update-ok.json").c_str());

  // A zip that carries something that is not a program: refused before a single
  // file moves, and nothing is left behind.
  if (!bad.empty()) {
    const std::string before = ReadAllText(dir + L"\\FlowLock.exe");
    std::string err2;
    const bool refused = appupdate::Install(bad, dir, FLOWLOCK_VERSION, L"--tray", 0, err2);
    printf("APPUPD bad ok=%d err=%s\n", refused ? 1 : 0, err2.c_str());
    check(!refused, "bad-refused");
    check(!err2.empty(), "bad-explained");
    check(ReadAllText(dir + L"\\FlowLock.exe") == before, "bad-changed-nothing");
    check(GetFileAttributesW((dir + L"\\FlowLock.exe.fl-old").c_str()) == INVALID_FILE_ATTRIBUTES,
          "bad-no-backup");
    bool stageLeft = false;
    for (const auto& ent : std::filesystem::directory_iterator(std::filesystem::path(dir), ec))
      if (ent.path().filename().wstring().rfind(L".fl-update-", 0) == 0) stageLeft = true;
    check(!stageLeft, "bad-no-staging");
  }

  // The rollback the guard performs when a new build never comes up.
  {
    const std::wstring pending = appupdate::StateDir() + L"\\pending.json";
    WriteAllText(dir + L"\\FlowLock.exe", "new-build");
    WriteAllText(dir + L"\\FlowLock.exe.fl-old", "good-build");
    nlohmann::json j;
    j["version"] = FLOWLOCK_VERSION;
    j["dir"] = Narrow(dir);
    j["args"] = "--tray";
    j["pid"] = 0;
    j["files"] = nlohmann::json::array();
    j["files"].push_back(nlohmann::json{{"name", "FlowLock.exe"},
                                       {"path", Narrow(dir + L"\\FlowLock.exe")},
                                       {"backup", Narrow(dir + L"\\FlowLock.exe.fl-old")}});
    WriteAllText(pending, j.dump(2));
    SetEnvironmentVariableW(L"FLOWLOCK_UPDATE_GUARD_SECS", L"2");
    const int guard = appupdate::RunGuard(Widen(FLOWLOCK_VERSION));
    check(guard == 2, "guard-gave-up");
    check(ReadAllText(dir + L"\\FlowLock.exe") == "good-build", "guard-put-the-old-build-back");
    check(ReadAllText(appupdate::StateDir() + L"\\update-failed.json").find(FLOWLOCK_VERSION) !=
              std::string::npos,
          "guard-said-so");
    DeleteFileW((appupdate::StateDir() + L"\\update-failed.json").c_str());
  }
  std::filesystem::remove_all(std::filesystem::path(root), ec);
  printf("APPUPD failed=%d\n", failed);
  fflush(stdout);
  return failed == 0 ? 0 : 1;
}

// The update, taken all the way: read a real feed over HTTPS, download, check the
// hash and the signature, run the installer, and read the version the machine
// ends up with. The only thing that is not real is the version it starts from:
// it pretends to be 1.5.1, which is what a person on the current release has.
std::string InstalledVersion() {
  static const wchar_t* kKey =
      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{6C2A9E44-5B71-4E3B-9A2C-1D7B3E5F8A10}_is1";
  HKEY k = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kKey, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return std::string();
  wchar_t buf[64] = {0};
  DWORD cb = sizeof(buf) - sizeof(wchar_t), type = 0;
  std::string out;
  if (RegQueryValueExW(k, L"DisplayVersion", nullptr, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && type == REG_SZ) {
    char narrow[64] = {0};
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, narrow, sizeof(narrow) - 1, nullptr, nullptr);
    out = narrow;
  }
  RegCloseKey(k);
  return out;
}

namespace {
std::wstring E2ELogPath() {
  wchar_t tmp[MAX_PATH] = {0};
  const DWORD n = GetTempPathW(MAX_PATH, tmp);
  if (n == 0) return L"update-e2e-app.log";
  return std::wstring(tmp, n) + L"update-e2e-app.log";
}
// The step's stdout redirect came back empty twice, so the probe keeps its own
// log as well: this file says how far it got even if the console is lost.
void E2ELine(const std::wstring& path, const char* s) {
  printf("%s\n", s);
  fflush(stdout);
  FILE* f = nullptr;
  if (_wfopen_s(&f, path.c_str(), L"a") == 0 && f) {
    fwrite(s, 1, strlen(s), f);
    fputc('\n', f);
    fclose(f);
  }
}
}  // namespace

int RunUpdateE2E(const std::wstring& cmdLine) {
  const std::wstring logPath = E2ELogPath();
  char buf[1024];
  snprintf(buf, sizeof(buf), "UPDATEE2E enter cmdLine=%s", Narrow(cmdLine).c_str());
  E2ELine(logPath, buf);
  // Setup closes the running app to replace its files and starts it again
  // afterwards with the same command line. That second run is the installed
  // build: there is nothing left for it to do, and it says so instead of
  // starting another install.
  wchar_t tmp[MAX_PATH] = {0};
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring marker = std::wstring(tmp) + L"update-e2e-launched.flag";
  if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES) {
    E2ELine(logPath, "UPDATEE2E restarted after the install, nothing to do");
    return 0;
  }
  const updater::Info info = updater::Check("1.5.1");
  snprintf(buf, sizeof(buf), "UPDATEE2E check ok=%d newer=%d version=%s size=%lld err=%s",
           info.ok ? 1 : 0, info.newer ? 1 : 0, info.version.c_str(), (long long)info.size,
           info.error.c_str());
  E2ELine(logPath, buf);
  if (!info.ok || !info.newer) return 1;
  const updater::Result r = updater::Fetch(info);
  snprintf(buf, sizeof(buf), "UPDATEE2E fetch ok=%d err=%s", r.ok ? 1 : 0, r.error.c_str());
  E2ELine(logPath, buf);
  if (!r.ok) return 1;
  const std::wstring appPath = L"C:\\Program Files\\FlowLock\\FlowLock.exe";
  std::string err;
  HANDLE m = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                         nullptr);
  if (m != INVALID_HANDLE_VALUE) CloseHandle(m);
  if (!updater::Run(r.path, appPath, err)) {
    snprintf(buf, sizeof(buf), "UPDATEE2E run ok=0 err=%s", err.c_str());
    E2ELine(logPath, buf);
    return 1;
  }
  // Setup is replacing this very file, so this process does not get to watch the
  // result: the step reads the installed version from the registry.
  E2ELine(logPath, "UPDATEE2E run ok=1 installer started");
  return 0;
}

int RunFpsProbe() {
  FramePresenter p;
  std::string why;
  if (!p.open(why)) {
    printf("FPSPROBE present=0 reason=%s\n", why.c_str());
    return 1;
  }
  sensors::SetFrameTimingDebug(true);
  const bool started = sensors::StartFrameTiming();
  sensors::SetFrameTimingPid(GetCurrentProcessId());
  printf("FPSPROBE driver=%s etw=%d pid=%lu\n", p.driver.c_str(), started ? 1 : 0,
         (unsigned long)GetCurrentProcessId());
  for (int i = 0; i < 90; i++) {  // warm up, and let the counter take its baseline
    p.frame(i);
    Sleep(16);
  }
  sensors::Read(GetCurrentProcessId());
  const double cpu0 = ProcCpuSeconds();
  for (int i = 0; i < 180; i++) {
    p.frame(i);
    Sleep(16);
  }
  const double cpu1 = ProcCpuSeconds();
  const sensors::Snapshot sn = sensors::Read(GetCurrentProcessId());
  printf("FPSPROBE fps=%.1f source=%s presents=%lld cpu=%.3f\n", sn.fps, sn.fpsSource, sensors::PresentEvents(),
         cpu1 - cpu0);
  printf("%s", sensors::FrameTimingReport().c_str());
  printf("FPSPROBE teardown 1 (debug off)\n");
  fflush(nullptr);
  sensors::SetFrameTimingDebug(false);
  printf("FPSPROBE teardown 2 (stop timing)\n");
  fflush(nullptr);
  sensors::StopFrameTiming();
  printf("FPSPROBE teardown 3 (close presenter)\n");
  fflush(nullptr);
  p.close();
  printf("FPSPROBE done fps=%.1f\n", sn.fps);
  fflush(nullptr);
  // A probe process has no state worth unwinding, and the display stack's
  // teardown is not what this test is about: leaving through the normal exit
  // path after closing a real-time session was what turned a good measurement
  // into 0xC0000409. The session is already stopped above, so nothing is left
  // behind on the machine.
  TerminateProcess(GetCurrentProcess(), sn.fps >= 30.0 ? 0 : 1);
  return sn.fps >= 30.0 ? 0 : 1;
}

// The strip's gate, the way the recording showed it failing: up on a desktop
// with no game, down over the game that was in front. This runs the decision
// itself, and checks the foreground pid the real gate compares against.
// --tray-selftest: with the window closed the client gives the History caches
// back, keeps answering, and History reloads when the window comes back. Needs
// the service, which is the configuration this ships in; without it the test
// says so instead of pretending to pass.
int RunTrayMemTest() {
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    printf("TRAYMEM %s %s %s\n", ok ? "PASS" : "FAIL", n, d.c_str());
  };
  auto ws = []() -> unsigned long long {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return 0;
    return (unsigned long long)pmc.WorkingSetSize;
  };
  Backend b(nullptr);
  for (int i = 0; i < 120 && !b.connected(); i++) Sleep(100);
  if (!b.connected()) {
    printf("TRAYMEM SKIP the service is not running, nothing to prove\n");
    return 0;
  }
  b.ShowUi();
  auto apps = b.historyApps();
  const std::string pick = apps.empty() ? std::string() : apps.front();
  auto days = b.appHistory(pick);
  auto conns = b.recentConnections(500);
  size_t a = 0, d = 0, c = 0;
  b.historyCacheSizes(&a, &d, &c);
  const unsigned long long openWs = ws();
  printf("TRAYMEM INFO open apps=%zu days=%zu conns=%zu ws=%llu\n", a, d, c, openWs);
  check("caches-filled", a > 0 && d + c >= days.size() + conns.size(),
        "the History tables came back from the service");
  b.HideUi();
  size_t a2 = 0, d2 = 0, c2 = 0;
  b.historyCacheSizes(&a2, &d2, &c2);
  const unsigned long long closedWs = ws();
  printf("TRAYMEM INFO closed apps=%zu days=%zu conns=%zu ws=%llu\n", a2, d2, c2, closedWs);
  check("caches-released", a2 == 0 && d2 == 0 && c2 == 0,
        "the History caches are empty after the window closes");
  Sleep(1500);
  check("status-keeps-polling", b.connected(), "the client still answers with the window closed");
  b.ShowUi();
  auto apps3 = b.historyApps();
  size_t a3 = 0, d3 = 0, c3 = 0;
  b.historyCacheSizes(&a3, &d3, &c3);
  check("history-reloads", a3 > 0 && apps3.size() == a3,
        "History asks the service again and comes back with rows");
  std::string err;
  const char* tmp = getenv("TEMP");
  const bool exported = b.exportTo(tmp ? tmp : ".", err);
  // The service writes the CSVs itself and refuses a caller that is not
  // elevated, which this probe is not. That refusal is the rule working, and the
  // export path itself is proven by its own CI step; anything else is a failure.
  const bool needsAdmin = err.find("administrator") != std::string::npos;
  check("export-after-reopen", exported || needsAdmin,
        exported ? std::string("both CSVs written")
                 : (needsAdmin ? std::string("refused a caller without administrator rights, as designed") : err));
  printf("TRAYMEM DONE failures=%d\n", fails);
  return fails == 0 ? 0 : 1;
}

int RunOsdGate() {
  struct Case {
    const char* name;
    const char* det;
    bool inGame, inFront, forced, fgGame, want;
  } cases[] = {
      {"desktop, nothing detected", "", true, false, false, false, false},
      {"desktop, game running behind it", "VALORANT", true, false, false, false, false},
      {"game in front", "VALORANT", true, true, false, false, true},
      {"game in front, overlay switched off", "VALORANT", false, true, false, false, false},
      {"forced up for testing", "", true, false, true, false, true},
      // The reported bug: an offline game sends no packets, so the traffic
      // detector reports nothing. The window is what keeps the strip up.
      {"offline game in front, no traffic", "", true, false, false, true, true},
      {"offline game, window not in front", "", true, false, false, false, false},
      {"known game, window check missed it", "VALORANT", true, true, false, false, true},
  };
  int bad = 0;
  for (const Case& c : cases) {
    const bool got = OsdGateShow(c.det, c.inGame, c.inFront, c.forced, c.fgGame);
    printf("OSDGATE case=\"%s\" det=%d inGame=%d inFront=%d forced=%d fgGame=%d show=%d want=%d %s\n", c.name,
           c.det[0] ? 1 : 0, c.inGame ? 1 : 0, c.inFront ? 1 : 0, c.forced ? 1 : 0, c.fgGame ? 1 : 0,
           got ? 1 : 0, c.want ? 1 : 0, got == c.want ? "ok" : "WRONG");
    if (got != c.want) bad++;
  }
  FramePresenter p;
  std::string why;
  if (p.open(why)) {
    SetForegroundWindow(p.hwnd);
    Sleep(150);
    DWORD fpid = 0;
    HWND fg = GetForegroundWindow();
    if (fg) GetWindowThreadProcessId(fg, &fpid);
    const bool same = fpid == GetCurrentProcessId();
    printf("OSDGATE foreground pid=%lu self=%lu same=%d gate_for_that_window=%d\n", (unsigned long)fpid,
           (unsigned long)GetCurrentProcessId(), same ? 1 : 0,
           OsdGateShow("presenting-window", true, same, false) ? 1 : 0);
    p.close();
  } else {
    printf("OSDGATE no window: %s\n", why.c_str());
  }
  printf("OSDGATE failures=%d\n", bad);
  return bad == 0 ? 0 : 1;
}

int RunOsdCost() {
  FramePresenter p;
  std::string why;
  if (!p.open(why)) {
    printf("OSDCOST present=0 reason=%s\n", why.c_str());
    return 1;
  }
  Config cfg;
  cfg.osd = true;  // the strip is forced up: no game is detected on a test machine
  cfg.osdMask = 95;
  cfg.osdLayout = 0;
  Backend back(nullptr);
  const Phase offFast = RunPhase(p, 300, false, nullptr, nullptr, false);
  const Phase onFast = RunPhase(p, 300, false, &cfg, &back, true);
  const Phase offPaced = RunPhase(p, 600, true, nullptr, nullptr, false);
  const Phase onPaced = RunPhase(p, 600, true, &cfg, &back, true);
  printf("OSDCOST unpaced fps_off=%.1f fps_on=%.1f cpu_off=%.3f cpu_on=%.3f\n", offFast.fps, onFast.fps,
         offFast.cpuSec, onFast.cpuSec);
  printf("OSDCOST paced mean_off=%.2f mean_on=%.2f p99_off=%.2f p99_on=%.2f over20_off=%.1f over20_on=%.1f "
         "over33_off=%.1f over33_on=%.1f\n",
         offPaced.meanMs, onPaced.meanMs, offPaced.p99Ms, onPaced.p99Ms, offPaced.over20, onPaced.over20,
         offPaced.over33, onPaced.over33);
  printf("OSDCOST osd_us=%.0f osd_calls=%d cpu_off=%.3f cpu_on=%.3f ws_off=%zuKB ws_on=%zuKB\n", onPaced.osdUs,
         onPaced.osdCalls, offPaced.cpuSec, onPaced.cpuSec, offPaced.wsKb, onPaced.wsKb);
  OsdShutdown();
  p.close();
  return 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
  g_inst = inst;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#ifdef FLOWLOCK_WEB_UI
  // The app says when it starts and when it stops. A process that ends without
  // either is a crash, and the difference between "the window closed" and "the
  // process vanished" is the whole diagnosis. Every line goes to the same log
  // the window keeps, opened and closed per line so a crash cannot lose it.
  {
    const std::wstring c0 = cmdLine ? cmdLine : L"";
    WebUiLog("start: pid=" + std::to_string((long)GetCurrentProcessId()) + " build=" + std::string(FLOWLOCK_VERSION) +
             " args=" + Narrow(c0));
  }
  std::set_terminate([] {
    WebUiLog("exit: std::terminate - an exception escaped a thread");
    std::_Exit(3);
  });
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* info) -> LONG {
    char buf[96]{};
    if (info && info->ExceptionRecord) {
      sprintf_s(buf, sizeof(buf), "exit: unhandled exception 0x%08lX at %p",
                (unsigned long)info->ExceptionRecord->ExceptionCode,
                (void*)info->ExceptionRecord->ExceptionAddress);
    } else {
      sprintf_s(buf, sizeof(buf), "exit: unhandled exception");
    }
    WebUiLog(buf);
    return EXCEPTION_EXECUTE_HANDLER;
  });
#endif
  // The service is the one shaping traffic when it is installed and running, so
  // the window becomes its client instead of starting a second engine over the
  // same packets. A run with a "--" switch is a test and keeps its own engine.
  const bool remoteMode =
      svc::ServiceRunning() && !(cmdLine && std::wstring(cmdLine).find(L"--") != std::wstring::npos);
  {
    std::wstring c0 = cmdLine ? cmdLine : L"";
    // The update's own modes run before anything else: the probe is how a
    // downloaded build proves it can start, and the guard is what puts the old
    // files back if a new build never does.
    if (c0.find(L"--probe-version=") != std::wstring::npos) return RunProbeVersion(c0);
    if (c0.find(L"--update-guard=") != std::wstring::npos)
      return appupdate::RunGuard(ArgValue(c0, L"--update-guard="));
    if (c0.find(L"--apply-update") != std::wstring::npos) return appupdate::RunApply();
    if (c0.find(L"--app-update-selftest=") != std::wstring::npos) return RunAppUpdateTest(c0);
    if (c0.find(L"--selftest-doctor") != std::wstring::npos) return SelfTestDoctor();
    if (c0.find(L"--tunnelmask-selftest") != std::wstring::npos) return SelfTestTunnelMask();
    if (c0.find(L"--conn-selftest") != std::wstring::npos) return SelfTestConn();
    if (c0.find(L"--quota-selftest") != std::wstring::npos) return SelfTestQuota();
    if (c0.find(L"--stats-selftest") != std::wstring::npos) return SelfTestStats();
    if (c0.find(L"--matchping-selftest") != std::wstring::npos) return SelfTestMatchPing();
    if (c0.find(L"--ipc-selftest") != std::wstring::npos) return SelfTestIpc();
    if (c0.find(L"--config-roundtrip") != std::wstring::npos) return ConfigRoundTrip();
    if (c0.find(L"--service-probe") != std::wstring::npos) return ProbeService();
    if (c0.find(L"--service-config-probe") != std::wstring::npos) return ProbeServiceConfig();
    if (c0.find(L"--service-install") != std::wstring::npos) {
      std::wstring err;
      if (!svc::Install(err)) {
        printf("service-install: %ls\n", err.c_str());
        return 1;
      }
      printf("service-install: installed\n");
      return 0;
    }
    if (c0.find(L"--service-uninstall") != std::wstring::npos) {
      std::wstring err;
      if (!svc::Uninstall(err)) {
        printf("service-uninstall: %ls\n", err.c_str());
        return 1;
      }
      printf("service-uninstall: removed\n");
      return 0;
    }
    if (c0.find(L"--service") != std::wstring::npos) return svc::Run();
    {
      size_t ep = c0.find(L"--export-stats=");
      if (ep != std::wstring::npos) return ExportStats(c0.substr(ep + 15));
    }
    #ifdef FLOWLOCK_WEB_UI
    if (c0.find(L"--webui-feed-selftest") != std::wstring::npos) return SelfTestWebUiFeed();
    if (c0.find(L"--webui-settings-selftest") != std::wstring::npos) return SelfTestWebUiSettings();
    #endif  // FLOWLOCK_WEB_UI
    if (c0.find(L"--sensors-selftest") != std::wstring::npos) return SelfTestSensors();
    if (c0.find(L"--prio-selftest") != std::wstring::npos) return SelfTestPriority();
    if (c0.find(L"--saver-selftest") != std::wstring::npos) return SelfTestSaver();
    if (c0.find(L"--saver-do-selftest") != std::wstring::npos) return SelfTestSaverDo();
    if (c0.find(L"--linemeasure-test") != std::wstring::npos) return SelfTestLineMeasure();
    if (c0.find(L"--ping-selftest") != std::wstring::npos) return SelfTestPingGuard();
    size_t dp = c0.find(L"--doctor-run=");
    if (dp != std::wstring::npos) return RunDoctorHeadless(_wtoi(c0.c_str() + dp + 13));
    if (c0.find(L"--fpsprobe") != std::wstring::npos) return RunFpsProbe();
    if (c0.find(L"--update-selftest") != std::wstring::npos) return RunUpdateTest();
    if (c0.find(L"--update-e2e") != std::wstring::npos) return RunUpdateE2E(c0);
    if (c0.find(L"--osdcost") != std::wstring::npos) return RunOsdCost();
    if (c0.find(L"--osdgate") != std::wstring::npos) return RunOsdGate();
    if (c0.find(L"--tray-selftest") != std::wstring::npos) return RunTrayMemTest();
    if (c0.find(L"--selftest-light") != std::wstring::npos) return SelfTestLight();
    if (c0.find(L"--vf-selftest") != std::wstring::npos) return SelfTestVoiceFix();
    if (c0.find(L"--vpn-selftest") != std::wstring::npos) return SelfTestVpn();
    if (c0.find(L"--ovpn-config-selftest") != std::wstring::npos) return SelfTestOvpnConfig();
    if (c0.find(L"--vpn-hosts-test") != std::wstring::npos) return SelfTestVpnHosts();
    {
      const size_t at = c0.find(L"--vpn-connect-test");
      if (at != std::wstring::npos) {
        std::wstring cc;
        if (at + 18 < c0.size() && c0[at + 18] == L'=') {
          cc = c0.substr(at + 19);
          // The command line can carry more flags after this one; the country is
          // the token up to the next space.
          const size_t sp = cc.find(L' ');
          if (sp != std::wstring::npos) cc = cc.substr(0, sp);
        }
        // --vpn-mode=ovpn runs the same test through the bundled client over
        // TCP 443 instead of Windows' own dialler.
        if (c0.find(L"--vpn-mode=ovpn") != std::wstring::npos) vpn::SetMode("ovpn");
        else vpn::SetMode("l2tp");
        return SelfTestVpnConnect(Narrow(cc));
      }
    }
    if (c0.find(L"--purge-rules") != std::wstring::npos) {
      LightRules lr;
      std::string e;
      if (!lr.open(e)) return 2;
      int n = lr.purgeAll();
      lr.close();
      return n >= 0 ? 0 : 1;
    }
  }
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\FlowLockSingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    HWND other = FindWindowW(L"FlowLockTrayWnd", nullptr);
    if (other) PostMessageW(other, WM_SHOWUI, 0, 0);
#ifdef FLOWLOCK_WEB_UI
    WebUiLog("exit: another instance is already running, asked it to show its window");
#endif
    return 0;
  }
  bool startInTray = std::wstring(cmdLine ? cmdLine : L"").find(L"--tray") != std::wstring::npos;

  // First run is decided before the config is loaded: no file means this is the
  // first time the app has ever started on this machine.
  g_state.firstRun = !std::filesystem::exists(FlowLockDataDir() / L"config.json");
  g_cfg.load();
  relays::SetHttpsOnly(!g_cfg.vpnAllowHttpMirrors);
  vpn::SetMode(g_cfg.vpnMode);
  std::string engageArg;  // --engage=<exe>: tests force game mode on for a name
  bool measureNow = false;  // --measure-now: start a real line measurement at launch
  {
    // optional preview switches used by the CI screenshot tour
    std::wstring c = cmdLine ? cmdLine : L"";
    auto num = [&](const wchar_t* k, int def) {
      size_t p = c.find(k);
      return p == std::wstring::npos ? def : _wtoi(c.c_str() + p + wcslen(k));
    };
    g_state.startTab = num(L"--tab=", 0);
    int th = num(L"--theme=", -1), lg = num(L"--lang=", -1);
    if (th >= 0) g_cfg.theme = th;
    if (lg >= 0) g_cfg.lang = lg;
    if (c.find(L"--osd") != std::wstring::npos) g_cfg.osd = true;
    if (c.find(L"--gamescroll") != std::wstring::npos) g_gameScrollDemo = 1;
    g_state.autoDoctor = num(L"--autodoctor=", 0);
    g_state.demoDoctor = num(L"--doctor-demo=", 0);
    g_state.vpnDemo = num(L"--vpn-demo=", 0);
    g_state.vpnList = num(L"--vpn-list=", 0);
    g_state.limitsDemo = num(L"--limits=", 0);
    g_state.bannerDemo = num(L"--banner-demo=", 0);
    g_state.updDemo = num(L"--update-demo=", 0);
    // CI only: the screenshot tour asks for a small window when the shot is
    // about the icon-only rail, which only a narrow window produces.
    {
      const size_t at = c.find(L"--win=");
      if (at != std::wstring::npos) {
        int ww = 0, hh = 0;
        if (swscanf_s(c.c_str() + at + 6, L"%dx%d", &ww, &hh) == 2) {
          g_state.winW = ww;
          g_state.winH = hh;
        }
      }
    }
    // The Speed Test page draws a state, not a history: the tour asks for one
    // of the states the page can be in (1 finished, 2 measuring, 3 failed).
    g_state.speedDemo = num(L"--speed-demo=", 0);
    if (c.find(L"--measure-now") != std::wstring::npos) measureNow = true;
    // The screenshot tour runs on a fresh profile, where every launch would
    // otherwise open the first-run card over the tab it is trying to capture.
    if (c.find(L"--no-firstrun") != std::wstring::npos) g_state.firstRun = false;
    if (c.find(L"--relay-demo") != std::wstring::npos) relays::UseDemoList();
    if (c.find(L"--vf-confirm") != std::wstring::npos) g_state.vfPreview = 2;
    if (c.find(L"--vf-downloading") != std::wstring::npos) g_state.vfPreview = 4;
    if (c.find(L"--vf-ready") != std::wstring::npos) g_state.vfPreview = 6;
    // Screenshot and CI aid: start with Save Mode already on, in one of its two
    // modes. The switch never comes back on by itself, so the tour has to ask
    // for it the same way it asks for a pill.
    if (c.find(L"--saver-mode=") != std::wstring::npos) g_cfg.saverMode = num(L"--saver-mode=", 0) == 1 ? 1 : 0;
    if (c.find(L"--saver-on") != std::wstring::npos) g_cfg.saverOn = true;
    if (c.find(L"--no-driver") != std::wstring::npos) g_cfg.noDriver = true;
    if (c.find(L"--light") != std::wstring::npos) { g_cfg.lightMode = true; g_cfg.noDriver = false; }
    size_t ep = c.find(L"--engage=");
    if (ep != std::wstring::npos) {
      std::wstring v = c.substr(ep + 9);
      size_t sp = v.find_first_of(L" \t\"");
      if (sp != std::wstring::npos) v = v.substr(0, sp);
      engageArg = Lower(Narrow(v));
    }
  }
  // The local Engine is only built when this process is the one shaping traffic.
  // With the service installed and running it is the engine, and a second one
  // here would only be containers nobody reads: the window asks the service.
  std::unique_ptr<Engine> localEngine;
  if (!remoteMode) localEngine = std::make_unique<Engine>(g_cfg);
  Backend back(remoteMode ? nullptr : localEngine.get());
  g_back = &back;
  g_state.cfg = &g_cfg;
  g_state.eng = &back;
  // Remote: the settings are the service's, read through the pipe, so the window
  // and the service can never disagree about what is being enforced.
  if (remoteMode) back.loadConfig(g_cfg);
  g_state.driverOff = g_cfg.noDriver;
  g_state.lightMode = g_cfg.lightMode && !g_cfg.noDriver;
  // Anything a previous run left behind (a crash, a killed process) is cleared
  // before this run creates its own rules.
  {
    LightRules stale;
    std::string e;
    if (stale.open(e)) {
      stale.purgeAll();
      stale.close();
    }
  }
  // One update check when the app starts, in every build and every mode, and
  // before any window opens: it runs on its own thread, so it can never delay or
  // block the window, and a failure is silent and logged. The request is a plain
  // GET of this app's own feed on this project's domain with nothing about the
  // machine, the install or the person in it: no id, no telemetry, and the only
  // query string is a cache-buster. A person can also ask for the check from the
  // interface; that is the same request, once per press.
  updater::StartCheck(false);

  if (remoteMode) {
    g_state.engineOk = true;  // the service is the engine; the window only asks
  } else if (g_state.driverOff) {
    g_state.engineOk = false;
  } else if (g_state.lightMode) {
    g_state.engineOk = localEngine->startLight(g_state.engineErr);
  } else {
    g_state.engineOk = localEngine->start(g_state.engineErr);
  }

  // CI aid: a measurement that starts with the window, so a recording of the
  // Speed Test page catches the needle over live numbers instead of a page
  // waiting for a press. It is the same run a press would start.
  if (measureNow && !remoteMode && localEngine) localEngine->measureLineNow();
  if (!engageArg.empty()) back.engage(engageArg);
  // Test hook: pin the guard's decision so a measurement can compare the same
  // traffic with and without the clamp. Not reachable from the interface.
  if (std::wstring(cmdLine ? cmdLine : L"").find(L"--ping-force") != std::wstring::npos)
    localEngine->forcePingGuard(true);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = TrayProc;
  wc.hInstance = inst;
  wc.lpszClassName = L"FlowLockTrayWnd";
  RegisterClassExW(&wc);
  g_tray = CreateWindowExW(WS_EX_TOOLWINDOW, L"FlowLockTrayWnd", L"FlowLock", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                           inst, nullptr);
  g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  AddTrayIcon();
  RegisterHotKey(g_tray, HOTKEY_PANIC, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'M');
  RegisterHotKey(g_tray, HOTKEY_GAME, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'G');
  SetTimer(g_tray, TIMER_TICK, 1000, nullptr);
  SetTimer(g_tray, TIMER_OSD, 500, nullptr);
  SettlePendingUpdate();
  {
    // The build before this one installed this version. Say so once, then forget it.
    const std::wstring ok = appupdate::StateDir() + L"\\update-ok.json";
    std::ifstream f(std::filesystem::path(ok), std::ios::binary);
    if (f) {
      nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
      if (j.is_object()) {
        updater::Ui u;
        u.phase = updater::Phase::Installed;
        u.version = j.value("version", std::string());
        u.current = FLOWLOCK_VERSION;
        updater::SetUi(u);
      }
      f.close();
      DeleteFileW(ok.c_str());
    }
  }

  // The web window is a surface on this runtime, not a replacement for it: it
  // starts here, after the tray, the timers, the hotkeys and the update settle
  // are all in place, and it returns so the loop below keeps running them. A
  // window that cannot open falls back to the built-in one.
  bool webSurface = false;
#ifdef FLOWLOCK_WEB_UI
  if (g_cfg.webUi) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring dist(exePath);
    dist = dist.substr(0, dist.find_last_of(L"\\")) + L"\\ui-web";
    std::string webErr;
    auto startEngine = [&](std::string& err) -> bool {
      // Which way this launch starts the engine, written down before the call:
      // a fast-fail inside the call leaves no exception and no reply line.
      if (g_engineStartTrace) g_engineStartTrace(remoteMode ? "host: remote mode" : "host: local mode");
      if (remoteMode) return svc::Start(err);
      if (!localEngine) {
        if (g_engineStartTrace) g_engineStartTrace("host: no local engine");
        return false;
      }
      return localEngine->start(err);
    };
    webSurface = StartWebUi(inst, back, dist, startEngine, &webErr);
    if (!webSurface) {
      const std::string why = webErr.empty() ? std::string("the window closed before it opened") : webErr;
      OutputDebugStringA(("web ui: " + why + "\n").c_str());
      const wchar_t* appData = _wgetenv(L"APPDATA");
      const std::filesystem::path marker =
          std::filesystem::path(appData ? appData : L".") / L"FlowLock" / "webui-fallback.txt";
      const bool automation = std::wstring(cmdLine ? cmdLine : L"").find(L"--no-firstrun") != std::wstring::npos;
      std::error_code warnEc;
      const bool warned = std::filesystem::exists(marker, warnEc);
      if (!automation && !warned) {
        std::filesystem::create_directories(marker.parent_path(), warnEc);
        std::ofstream(marker) << why << "\n";
        MessageBoxA(nullptr,
                    ("The new window could not start, so FlowLock opened with its built-in window.\n\n" + why).c_str(),
                    "FlowLock", MB_ICONWARNING);
      }
    }
  }
#endif

  if (webSurface) {
    // Started at sign-in: the window is there when he opens it, and the tray is
    // what he sees until then, exactly as in the built-in build.
    if (startInTray) HideWebUi();
  } else if (!startInTray || !g_state.engineOk) {
    ShowUi();
  } else {
    EmptyWorkingSet(GetCurrentProcess());
  }

  bool quit = false;
  while (!quit) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) { quit = true; break; }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (quit) break;
#ifdef FLOWLOCK_WEB_UI
    if (webSurface && WebUiPageFailed()) {
      // The window opened but its page never drew anything. Close that surface
      // and use the window built into this same binary: a page that cannot run
      // is a fallback, not an app that does not work.
      StopWebUi();
      webSurface = false;
      const bool automation = std::wstring(cmdLine ? cmdLine : L"").find(L"--no-firstrun") != std::wstring::npos;
      if (!automation) {
        MessageBoxW(nullptr,
                    L"FlowLock's new window loaded but never drew its page, so FlowLock opened its built-in "
                    L"window instead. Everything still works from there.\n\n"
                    L"The reason is written to webui.log beside FlowLock.exe, or in %LOCALAPPDATA%\\FlowLock.",
                    L"FlowLock", MB_ICONWARNING | MB_OK);
      }
      ShowUi();
    }
#endif
    if (g_ui.alive()) {
      if (g_ui.wantsClose()) HideUi();
      else g_ui.frame();
    } else {
      MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT);
    }
  }

#ifdef FLOWLOCK_WEB_UI
  StopWebUi();
  WebUiLog("exit: message loop ended, shutting down normally");
#endif
  g_ui.destroy();
  OsdShutdown();
  OverlayShutdown();
  UnregisterHotKey(g_tray, HOTKEY_PANIC);
  UnregisterHotKey(g_tray, HOTKEY_GAME);
  KillTimer(g_tray, TIMER_TICK);
  KillTimer(g_tray, TIMER_OSD);
  Shell_NotifyIconW(NIM_DELETE, &g_nid);
  // The tray, the timers and the hotkeys are gone, so nothing can reach the
  // backend through the global any more: drop the pointer here, before this
  // frame is unwound and the object it points at is destroyed. Destroying the
  // backend also stops its polling thread, which has to happen while the engine
  // it polls is still alive, so the object stays a local of this function.
  g_back = nullptr;
  if (localEngine) localEngine->stop();
  g_cfg.save();
  if (mutex) CloseHandle(mutex);
#ifdef FLOWLOCK_WEB_UI
  WebUiLog("exit: wWinMain returning 0");
#endif
  return 0;
}
