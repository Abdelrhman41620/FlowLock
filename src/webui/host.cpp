#include "webui/host.h"
#include "util.h"

#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <functional>
#include <wrl.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>
#include <shlobj.h>

#include "nlohmann/json.hpp"

#include <condition_variable>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <shellapi.h>

#include "backend.h"
#include "core/doctor.h"
#include "core/engine.h"
#include "core/relays.h"
#include "core/snapshotjson.h"
#include "core/vpn.h"
#include "core/websocket.h"
#include "ui/voicefix.h"
#include "webui/appicon_png.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

WebSocketFeed g_feed;
std::mutex g_snapMu;
std::string g_snap = "{}";
ComPtr<ICoreWebView2Controller> g_controller;
std::function<bool(std::string&)> g_startEngine;
HWND g_hwnd = nullptr;
bool g_closed = false;
// The frame pump and the engine handle, set once by StartWebUi. The window's
// own timer asks for a frame and the app's message loop delivers the WM_TIMER,
// so the page is fed while the tray, the OSD and the hotkeys run.
Backend* g_backend = nullptr;
std::function<void()> g_tick;

// The page has to prove it drew something. A window whose page never runs is a
// window with nothing in it, and that is the one failure a person cannot
// describe beyond "it does not work". So the page is watched: a probe reads the
// page's own root element once a second, and if it stays empty past the grace
// period the reason is written to the log and the flag below tells the caller
// to fall back to the built-in window instead of leaving him with a dead one.
std::atomic<bool> g_pageReady{false};
std::atomic<bool> g_pageFailed{false};
std::atomic<int> g_probeEmpty{0};
ULONGLONG g_pageAt = 0;
constexpr ULONGLONG kPageGraceMs = 12000;
constexpr int kProbeEmptyLimit = 3;
bool g_webStarted = false;

// ---- the log -------------------------------------------------------------
//
// Every writable thing the app needs at run time, in one per-user place:
// %LOCALAPPDATA%\FlowLock. Never inside the install folder, which is under
// Program Files for an installed copy.
std::wstring LocalAppDir() {
  PWSTR local = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
    dir = std::wstring(local) + L"\\FlowLock";
    CoTaskMemFree(local);
  }
  return dir;
}

std::wstring UserDataDir() {
  const std::wstring base = LocalAppDir();
  return base.empty() ? std::wstring() : base + L"\\WebView2";
}

// One plain line per event, in a file he can open: next to the exe when that
// folder is writable, otherwise %LOCALAPPDATA%\FlowLock\webui.log. It records
// what the host did, never what the page typed, and it is small on purpose.
// The browser that travels with the app: WebView2's Fixed Version runtime,
// shipped inside the installer so the window does not depend on what happens to
// be installed on the machine. Layout is
//   <exe dir>\WebView2Runtime\Microsoft.WebView2.FixedVersionRuntime.<ver>.x64\msedgewebview2.exe
// Empty when the build shipped none, and then the installed Evergreen runtime is
// used instead.
std::wstring BundledRuntime() {
  wchar_t exe[MAX_PATH]{};
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return std::wstring();
  const std::filesystem::path root = std::filesystem::path(exe).parent_path() / L"WebView2Runtime";
  std::error_code ec;
  if (!std::filesystem::is_directory(root, ec)) return std::wstring();
  for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
    if (!entry.is_directory()) continue;
    const auto exePath = entry.path() / L"msedgewebview2.exe";
    if (std::filesystem::exists(exePath, ec)) return entry.path().wstring();
  }
  return std::wstring();
}

std::filesystem::path g_logPath;
std::mutex g_logMu;

void OpenLog() {
  wchar_t exe[MAX_PATH]{};
  if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) {
    const std::filesystem::path dir = std::filesystem::path(exe).parent_path();
    std::ofstream probe(dir / L"webui.log", std::ios::app);
    if (probe) {
      g_logPath = dir / L"webui.log";
      return;
    }
  }
  const std::wstring base = LocalAppDir();
  if (!base.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(base, ec);
    g_logPath = std::filesystem::path(base) / L"webui.log";
  }
}

void LogLine(const std::string& what) {
  std::lock_guard<std::mutex> lock(g_logMu);
  if (g_logPath.empty()) return;
  std::ofstream f(g_logPath, std::ios::app);
  if (!f) return;
  const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  f << now << " " << what << "\n";
}

constexpr UINT_PTR kSnapTimer = 1;
constexpr UINT kSnapEveryMs = 1000;
// One command in flight is all the page may ask for, and only these commands
// exist. Nothing else the page sends is executed.
constexpr UINT kReplyMessage = WM_APP + 1;

// The page reads this before any of its own script runs, so the port and the
// token never appear in a URL, a history entry or a log line.
std::wstring BootScript(uint16_t port, const std::string& token) {
  std::wstring js = L"window.__FLOWLOCK_BOOT__ = { port: ";
  js += std::to_wstring(port);
  js += L", token: \"";
  js += std::wstring(token.begin(), token.end());
  js += L"\" };";
  // The page's own failures go into the same log. A blank window with nothing
  // written down is the one outcome that cannot be diagnosed from a screenshot.
  js += L"\n(function(){"
        L"function send(t){try{window.chrome.webview.postMessage({type:'console',text:String(t)});}catch(e){}}"
        L"var e0=console.error;console.error=function(){send(Array.prototype.join.call(arguments,' '));e0.apply(console,arguments);};"
        L"window.addEventListener('error',function(ev){send('error: '+ev.message+' @'+(ev.filename||'')+':'+(ev.lineno||0));});"
        L"window.addEventListener('unhandledrejection',function(ev){send('rejection: '+((ev.reason&&ev.reason.message)||ev.reason));});"
        L"})();";
  return js;
}

// A message the host draws itself, for the cases where the page cannot: no
// WebView2 runtime, or no page to load. Plain window text, not a web page.
void ShowTextWindow(const std::wstring& title, const std::wstring& body) {
  if (!g_hwnd) return;
  CreateWindowExW(0, L"STATIC", title.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                  36, 28, 900, 26, g_hwnd, nullptr, nullptr, nullptr);
  HWND detail = CreateWindowExW(0, L"STATIC", body.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                36, 62, 900, 260, g_hwnd, nullptr, nullptr, nullptr);
  for (HWND h : {GetWindow(g_hwnd, GW_CHILD), detail}) {
    if (h) SendMessageW(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
  }
}

// Shown inside the page when navigation itself fails: the error code, and the
// one thing to look at next.
void ShowPageError(ICoreWebView2* web, int status) {
  if (!web) return;
  const std::wstring html =
      L"<html><head><meta charset='utf-8'><style>body{background:#16110f;color:#f4efef;"
      L"font-family:'Segoe UI',sans-serif;margin:0;display:flex;align-items:center;"
      L"justify-content:center;height:100vh}div{max-width:640px;padding:32px}"
      L"h1{font-size:22px;font-weight:600;margin:0 0 10px}p{color:#a69a9d;line-height:1.6;margin:0 0 10px}"
      L"code{color:#f4efef}</style></head><body><div><h1>The page did not load</h1>"
      L"<p>FlowLock's window could not open its own page. The log next to FlowLock.exe says why.</p>"
      L"<p>Status <code>" +
      std::to_wstring(status) + L"</code></p></div></body></html>";
  web->NavigateToString(html.c_str());
}

std::wstring FileUrl(const std::wstring& path) {
  std::wstring url = L"file:///";
  for (const wchar_t c : path) url += (c == L'\\') ? L'/' : c;
  return url;
}

// The five frames the page reads that are not built from the engine: the line
// test's own state, the tunnel, the country list, the Doctor and Voice Fix.
// Declared here because the frame is assembled above them in this file.
nlohmann::json SpeedTestFrame(Backend& b);
nlohmann::json VpnFrame();
nlohmann::json VpnListFrame();
nlohmann::json DoctorFrame();
nlohmann::json VoiceFrame();

void PumpSnapshots(Backend* backend) {
  // One frame per tick, built on the window thread and handed to the feed as a
  // finished string: the engine is never read from the socket thread. Step one
  // of the binding sends the read-only frame; nothing here asks the engine to
  // do anything.
  std::string json = BuildLiveFrameJson(*backend);
  // Each app row also carries the icon of its own exe, read from the file the
  // engine named. It is the artwork the desktop window already draws, so the
  // page shows the same icon for the same program. A row whose icon cannot be
  // read simply has no icon field, and the page draws its own glyph rather than
  // an empty square. Two new exes are read per frame, so the first frames stay
  // on time and the icons fill in over a couple of seconds.
  AppIconsFrameTick();
  try {
    nlohmann::json doc = nlohmann::json::parse(json);
    auto apps = doc.find("apps");
    if (apps != doc.end() && apps->is_array()) {
      for (auto& app : *apps) {
        const auto path = app.find("path");
        if (path == app.end() || !path->is_string()) continue;
        const std::string url = AppIconDataUrl(path->get<std::string>(), 32);
        if (!url.empty()) app["icon"] = url;
      }
    }
    // The pages that are not about the engine's counters. Every field here is
    // the module's own answer, read on the window thread once a second, and the
    // country list keeps its own 30-minute refresh while the window is open.
    relays::Tick();
    doc["speedTest"] = SpeedTestFrame(*backend);
    doc["vpn"] = VpnFrame();
    doc["vpnList"] = VpnListFrame();
    doc["doctor"] = DoctorFrame();
    doc["voice"] = VoiceFrame();
    json = doc.dump();
  } catch (...) {
    // A frame that will not parse is not worth a crash or a blank screen: the
    // page gets the frame the engine produced, without icons.
  }
  std::lock_guard<std::mutex> lock(g_snapMu);
  g_snap.swap(json);
}

// ---- commands -----------------------------------------------------------
//
// The page posts one JSON object; this thread does the engine call; the answer
// goes back to the page as an ACK carrying the state the engine actually
// reports. The page flips nothing until that ACK lands, so a command that the
// engine never took never shows as done.
struct CommandJob {
  std::string id;
  std::string cmd;
  // app.rule uses this: the program's exe name, and the state asked for.
  std::string arg;
  bool on = false;
  // Everything the page sent, for the commands that carry more than one value
  // (a limit's two directions, a quota's period and action). Read through the
  // Arg* helpers below, which answer a wrong type instead of throwing.
  nlohmann::json args;
};

std::mutex g_cmdMu;
std::condition_variable g_cmdCv;
std::deque<CommandJob> g_cmds;
bool g_cmdStop = false;
std::thread g_cmdThread;

// ---- the pages that are not about the engine's counters -------------------
//
// Connection Doctor, the VPN and Voice Fix live in this process, not in the
// engine: they are the same modules the built-in window drives, so the page
// asks for them here and reads their own state back in the frame. Nothing is
// duplicated and nothing is faked.
Doctor g_doctor;

// The Voice Fix download, exactly as the built-in window runs it: fetch the
// official release, download it, check it against the hash GitHub publishes,
// and only then offer to run it. The states are the same six.
enum class VfDl { Idle = 0, Fetching = 3, Downloading = 4, Verifying = 5, Ready = 6, Failed = 7 };
std::atomic<VfDl> g_vfState{VfDl::Idle};
std::atomic<uint64_t> g_vfGot{0}, g_vfTotal{0};
std::thread g_vfThread;
std::mutex g_vfMtx;
std::string g_vfErr, g_vfTag;
std::wstring g_vfFile;


std::string WideToUtf8(const std::wstring& w) {
  if (w.empty()) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string out((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out.data(), n, nullptr, nullptr);
  return out;
}

// ---- the five frames -----------------------------------------------------

nlohmann::json SpeedTestFrame(Backend& b) {
  const LineTestInfo lt = b.lineTest();
  return nlohmann::json{{"phase", lt.phase},
                        {"running", b.measuringLine()},
                        {"downMbps", lt.downBps * 8.0 / 1e6},
                        {"upMbps", lt.upBps * 8.0 / 1e6},
                        {"at", (int64_t)(lt.atUnix * 1000.0)},
                        {"fail", lt.failCode}};
}

nlohmann::json VpnFrame() {
  const char* errKey = vpn::ErrorKey();
  const char* probKey = vpn::ProblemKey();
  return nlohmann::json{{"state", (int)vpn::GetState()},
                        {"stage", (int)vpn::GetStage()},
                        {"stageRelay", vpn::StageRelay()},
                        {"transport", vpn::StageTransport()},
                        {"lastTransport", vpn::LastTransport()},
                        {"mode", vpn::Mode()},
                        {"configured", vpn::Configured()},
                        {"relay", vpn::RelayHost()},
                        {"detail", vpn::Detail()},
                        {"error", errKey ? errKey : ""},
                        {"problem", probKey ? probKey : ""},
                        {"ovpn", vpn::OvpnAvailable()}};
}

nlohmann::json VpnListFrame() {
  const relays::Snapshot rs = relays::Current();
  nlohmann::json countries = nlohmann::json::array();
  for (const auto& c : rs.countries) {
    countries.push_back(nlohmann::json{{"code", c.code}, {"name", c.name}, {"relays", c.relays}});
  }
  return nlohmann::json{{"have", rs.have},
                        {"stale", rs.stale},
                        {"relays", rs.relays},
                        {"selected", relays::SelectedCode()},
                        {"fetchedAt", (int64_t)(rs.fetchedAt * 1000)},
                        {"error", relays::LastError()},
                        {"host", relays::LastHost()},
                        {"countries", countries}};
}

nlohmann::json DoctorFrame() {
  const DoctorSnapshot s = g_doctor.snapshot();
  nlohmann::json targets = nlohmann::json::array();
  const DoctorTarget* rows[3] = {&s.in.gw, &s.in.net[0], &s.in.net[1]};
  for (const DoctorTarget* t : rows) {
    if (!t || t->addr.empty()) continue;
    targets.push_back(nlohmann::json{{"label", t->label},
                                     {"addr", t->addr},
                                     {"sent", t->sent},
                                     {"lost", t->lost},
                                     {"avg", t->avg},
                                     {"jitter", t->jitter},
                                     {"max", t->maxMs},
                                     {"lossPct", t->lossPct()}});
  }
  const char* key = VerdictKey(s.verdict);
  return nlohmann::json{{"running", s.running},
                        {"done", s.done},
                        {"progress", s.progress},
                        {"verdict", (int)s.verdict},
                        {"verdictKey", key ? key : ""},
                        {"adapter", s.adapter},
                        {"wifi", s.in.wifi},
                        {"haveGateway", s.in.haveGateway},
                        {"targets", targets}};
}

nlohmann::json VoiceFrame() {
  // The install check reads the registry and the disk, so it is done once every
  // five seconds rather than once a frame.
  static TalkUInfo info;
  static double lastScan = -1000.0;
  const double now = (double)GetTickCount64() / 1000.0;
  if (now - lastScan > 5.0) {
    info = DetectTalkU();
    lastScan = now;
  }
  std::string err, tag, file;
  {
    std::lock_guard<std::mutex> lk(g_vfMtx);
    err = g_vfErr;
    tag = g_vfTag;
    file = WideToUtf8(g_vfFile);
  }
  return nlohmann::json{{"installed", info.installed},
                        {"version", WideToUtf8(info.version)},
                        {"path", WideToUtf8(info.exe)},
                        {"state", (int)g_vfState.load()},
                        {"got", (int64_t)g_vfGot.load()},
                        {"total", (int64_t)g_vfTotal.load()},
                        {"tag", tag},
                        {"error", err},
                        {"file", file}};
}

// One line per command in %APPDATA%\FlowLock\webui.log: what the page asked,
// what the engine answered, and when. The engine has no line of its own for an
// engage, so this is the record a real run is checked against.
void LogCommand(const CommandJob& job, const std::string& reply) {
  LogLine("cmd=" + job.cmd + " id=" + job.id + " reply=" + reply);
}

// The page sends plain JSON, and a value of the wrong type is answered rather
// than thrown: a malformed argument is a refusal the page can show, not a
// command thread that ends on an exception.
std::string ArgStr(const nlohmann::json& a, const char* key, const std::string& def = std::string()) {
  if (!a.is_object() || !a.contains(key)) return def;
  const auto& v = a[key];
  if (v.is_string()) return v.get<std::string>();
  if (v.is_number_integer()) return std::to_string(v.get<long long>());
  return def;
}

int ArgInt(const nlohmann::json& a, const char* key, int def) {
  if (!a.is_object() || !a.contains(key)) return def;
  const auto& v = a[key];
  if (v.is_boolean()) return v.get<bool>() ? 1 : 0;
  if (!v.is_number()) return def;
  const double d = v.get<double>();
  if (!(d == d)) return def;  // NaN is not a number we take
  if (d > 1000000.0) return 1000000;
  if (d < -1000000.0) return -1000000;
  return (int)d;
}

bool ArgBool(const nlohmann::json& a, const char* key, bool def) {
  if (!a.is_object() || !a.contains(key)) return def;
  const auto& v = a[key];
  if (v.is_boolean()) return v.get<bool>();
  if (v.is_number()) return v.get<double>() != 0.0;
  return def;
}

int ClampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// The only commands that exist. Adding one here is the only way to make the
// host act on anything the page sends.
std::string RunCommand(Backend& b, const CommandJob& job) {
  nlohmann::json out{{"id", job.id}, {"ok", false}};
  if (job.cmd == "engine.start") {
    // A lifecycle action, not a network command: it starts the engine this
    // launch would have started, and reports what the engine did. The page
    // shows "starting" only when this answer says it started.
    std::string err;
    LogLine("engine.start: calling the start handler");
    const bool started = g_startEngine ? g_startEngine(err) : false;
    LogLine(std::string("engine.start: handler returned ") + (started ? "true" : "false") +
            (err.empty() ? "" : (" err=" + err)));
    out["ok"] = started;
    out["state"] = nlohmann::json{{"started", started}, {"engine", b.running()}};
    if (!started) out["error"] = err.empty() ? "the engine did not start" : err;
  } else if (job.cmd == "gameMode.on") {
    // Never without a game. Engine::engage falls back to whatever the detector
    // has, and with nothing detected that means engaging with an empty game and
    // holding the line back for no reason. The built-in window refuses this
    // case, and so does this one.
    const std::string game = b.detectedGame();
    if (game.empty()) {
      out["state"] = nlohmann::json{{"gameMode", b.engaged()}};
      out["error"] = "no game is detected";
    } else {
      b.engage(game, false);
      const bool on = b.engaged();
      out["ok"] = on;
      out["state"] = nlohmann::json{{"gameMode", on}};
      if (!on) out["error"] = "the engine did not take it";
    }
  } else if (job.cmd == "gameMode.off") {
    // The page's Exit is the same order the engine's own UI sends: disengage,
    // then report what the engine says it is now doing.
    b.disengage();
    const bool on = b.engaged();
    out["ok"] = !on;
    out["state"] = nlohmann::json{{"gameMode", on}};
    if (on) out["error"] = "the engine did not take it";
  } else if (job.cmd == "app.pick") {
    // Add app: the Windows program picker, owned by the window, returning the
    // chosen exe's full path. The page takes the file name from it and registers
    // the program through app.rule, so nothing is added that the engine cannot
    // name.
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"Programs\0*.exe\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Add a program to FlowLock";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool chose = GetOpenFileNameW(&ofn) == TRUE;
    out["ok"] = chose;
    out["state"] = nlohmann::json{{"path", chose ? WideToUtf8(file) : std::string()}};
    if (!chose) out["error"] = "nothing was chosen";
  } else if (job.cmd == "app.builtin") {
    // The built-in window, on request: some things will always live there, and
    // he must not be locked out of his own app. The host does not create it -
    // it asks the app's own message loop to, so the window is built on the
    // thread that owns it. The message number is WM_APP + 5 in main.cpp.
    HWND tray = FindWindowW(L"FlowLockTrayWnd", L"FlowLock");
    const bool posted = tray && PostMessageW(tray, WM_APP + 5, 0, 0);
    out["ok"] = posted;
    out["state"] = nlohmann::json{{"window", "builtin"}};
    if (!posted) out["error"] = "the app window could not be asked to open";
  } else if (job.cmd == "app.rule") {
    // Block or unblock one program. The flag is the same one the app's own
    // switch writes, and the page does not flip anything itself: the next frame
    // carries the program's blocked state, so a rule that did not save shows as
    // not saved.
    // The answer is whether the rule is really set now, read back through the
    // same config the engine enforces, not an assumption that the call worked.
    const bool took = b.setAppRule(job.arg, job.on);
    out["ok"] = took;
    out["state"] = nlohmann::json{{"exe", job.arg}, {"blocked", job.on}};
    if (!took) {
      out["error"] = job.arg.empty() ? std::string("no program was named")
                                     : std::string("the rule did not save");
    }
  } else if (job.cmd == "speedtest.run") {
    // The same measurement the app's own Measure button starts, from the same
    // engine. A run already in flight is answered as such, not queued twice.
    const bool accepted = b.measureLineNow();
    out["ok"] = accepted;
    out["state"] = nlohmann::json{{"running", b.measuringLine()}};
    if (!accepted) out["error"] = "a line test is already running";
  } else if (job.cmd == "vpn.connect") {
    // The country the page picked, then the same Start the built-in window
    // calls. Start returns as soon as the worker is running, so this answer
    // means "a connect began", and the frame says what it is doing.
    if (!job.arg.empty()) relays::Select(job.arg);
    const std::string id = vpn::LocationId();
    if (id.empty()) {
      out["error"] = "no country is chosen";
    } else {
      const bool started = vpn::Start(id);
      out["ok"] = started;
      out["state"] = nlohmann::json{{"vpn", (int)vpn::GetState()}, {"country", id}};
      if (!started) {
        const char* why = vpn::ProblemKey();
        out["error"] = (why && why[0]) ? std::string(why) : std::string("the tunnel did not start");
      }
    }
  } else if (job.cmd == "vpn.disconnect") {
    vpn::Stop();
    const int state = (int)vpn::GetState();
    out["ok"] = state != (int)vpn::State::Connected;
    out["state"] = nlohmann::json{{"vpn", state}};
    if (!out["ok"].get<bool>()) out["error"] = "the tunnel is still up";
  } else if (job.cmd == "vpn.refresh") {
    // The country list's own refresh, in the background: the page reads the
    // result from the frame, never from this answer.
    relays::RefreshAsync();
    out["ok"] = true;
    out["state"] = nlohmann::json{{"refreshing", true}};
  } else if (job.cmd == "vpn.mode") {
    if (job.arg == "l2tp" || job.arg == "ovpn") vpn::SetMode(job.arg);
    const std::string now = vpn::Mode();
    out["ok"] = now == job.arg;
    out["state"] = nlohmann::json{{"mode", now}};
    if (!out["ok"].get<bool>()) out["error"] = "the transport did not change";
  } else if (job.cmd == "doctor.run") {
    int secs = job.arg.empty() ? 12 : std::atoi(job.arg.c_str());
    if (secs < 5) secs = 5;
    if (secs > 60) secs = 60;
    g_doctor.start(secs);
    out["ok"] = true;
    out["state"] = nlohmann::json{{"doctor", "running"}, {"seconds", secs}};
  } else if (job.cmd == "doctor.cancel") {
    g_doctor.cancel();
    out["ok"] = true;
  } else if (job.cmd == "history.apps") {
    nlohmann::json apps = nlohmann::json::array();
    for (const auto& a : b.historyApps()) apps.push_back(a);
    out["ok"] = true;
    out["state"] = nlohmann::json{{"apps", apps}};
  } else if (job.cmd == "history.app") {
    nlohmann::json days = nlohmann::json::array();
    for (const auto& d : b.appHistory(job.arg)) {
      days.push_back(nlohmann::json{{"day", d.day}, {"down", d.down}, {"up", d.up}});
    }
    out["ok"] = true;
    out["state"] = nlohmann::json{{"app", job.arg}, {"days", days}};
  } else if (job.cmd == "history.connections") {
    nlohmann::json conns = nlohmann::json::array();
    for (const auto& e : b.recentConnections(200)) {
      conns.push_back(nlohmann::json{{"ts", e.ts},
                                     {"app", e.app},
                                     {"remote", e.remote},
                                     {"port", e.remotePort},
                                     {"verdict", (int)e.verdict},
                                     {"rule", e.rule}});
    }
    out["ok"] = true;
    out["state"] = nlohmann::json{{"connections", conns}};
  } else if (job.cmd == "history.export") {
    // Both CSVs into the user's Downloads folder, which is where he would look
    // for them. The engine writes them when the service owns the data.
    PWSTR downloads = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloads))) {
      dir = downloads;
      CoTaskMemFree(downloads);
    }
    std::string err;
    const bool wrote = !dir.empty() && b.exportTo(WideToUtf8(dir), err);
    out["ok"] = wrote;
    out["state"] = nlohmann::json{{"dir", WideToUtf8(dir)}};
    if (!wrote) out["error"] = err.empty() ? std::string("the files could not be written") : err;
  } else if (job.cmd == "voice.download") {
    const VfDl now = g_vfState.load();
    if (now == VfDl::Fetching || now == VfDl::Downloading || now == VfDl::Verifying) {
      out["error"] = "a download is already running";
    } else {
      {
        std::lock_guard<std::mutex> lk(g_vfMtx);
        g_vfErr.clear();
        g_vfTag.clear();
      }
      g_vfGot = 0;
      g_vfTotal = 0;
      g_vfState = VfDl::Fetching;
      if (g_vfThread.joinable()) g_vfThread.join();
      g_vfThread = std::thread([] {
        TalkURelease rel;
        std::string err;
        if (!FetchTalkURelease(rel, err)) {
          {
            std::lock_guard<std::mutex> lk(g_vfMtx);
            g_vfErr = err;
          }
          g_vfState = VfDl::Failed;
          return;
        }
        {
          std::lock_guard<std::mutex> lk(g_vfMtx);
          g_vfTag = rel.tag;
        }
        g_vfState = VfDl::Downloading;
        const std::wstring outFile = TalkUDownloadPath();
        if (!DownloadTalkU(rel, outFile, &g_vfGot, &g_vfTotal, err)) {
          {
            std::lock_guard<std::mutex> lk(g_vfMtx);
            g_vfErr = err;
          }
          g_vfState = VfDl::Failed;
          return;
        }
        g_vfState = VfDl::Verifying;
        std::string hex;
        if (!Sha256FileHex(outFile, hex, err) || hex != rel.sha256) {
          DeleteFileW(outFile.c_str());
          {
            std::lock_guard<std::mutex> lk(g_vfMtx);
            g_vfErr = hex.empty()
                          ? err
                          : "the downloaded file does not match the hash GitHub publishes - deleted it, "
                            "nothing was installed";
          }
          g_vfState = VfDl::Failed;
          return;
        }
        {
          std::lock_guard<std::mutex> lk(g_vfMtx);
          g_vfFile = outFile;
        }
        g_vfState = VfDl::Ready;
      });
      out["ok"] = true;
      out["state"] = nlohmann::json{{"voice", (int)g_vfState.load()}};
    }
  } else if (job.cmd == "voice.run") {
    // The verified file only, and only once its hash matched. This is the same
    // ShellExecute the built-in window does: TalkU's own installer, visibly.
    // With nothing downloaded but TalkU already on the machine, the same press
    // opens TalkU itself, which is the only thing left to do there.
    std::wstring file;
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      file = g_vfFile;
    }
    if (!file.empty() && g_vfState.load() == VfDl::Ready) {
      const HINSTANCE ran = ShellExecuteW(g_hwnd, L"open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      out["ok"] = ((INT_PTR)ran > 32);
      out["state"] = nlohmann::json{{"ran", "installer"}};
      if (!out["ok"].get<bool>()) out["error"] = "Windows did not start the installer";
    } else {
      const TalkUInfo found = DetectTalkU();
      if (found.installed && !found.exe.empty()) {
        const HINSTANCE ran = ShellExecuteW(g_hwnd, L"open", found.exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        out["ok"] = ((INT_PTR)ran > 32);
        out["state"] = nlohmann::json{{"ran", "talku"}};
        if (!out["ok"].get<bool>()) out["error"] = "Windows did not start TalkU";
      } else {
        out["error"] = "nothing verified to run";
      }
    }
  } else if (job.cmd == "voice.discard") {
    std::wstring file;
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      file = g_vfFile;
      g_vfFile.clear();
      g_vfErr.clear();
    }
    if (!file.empty()) DeleteFileW(file.c_str());
    g_vfState = VfDl::Idle;
    out["ok"] = true;
  } else if (job.cmd == "settings.read") {
    // The switches the page drives and the values behind them, read from the
    // config the engine enforces. The frame carries the same block every
    // second, so the page reads this once and then follows the frame.
    out["ok"] = true;
    out["state"] = nlohmann::json{{"settings", SettingsJson(b)}};
  } else if (job.cmd == "app.limit") {
    // One program's ceiling, written where the app's own window writes it, and
    // answered with the value read back: a limit that did not save never shows
    // as set. 0 in either direction means unlimited, as it does in the config.
    const std::string exe = ArgStr(job.args, "exe");
    const int downKB = ClampInt(ArgInt(job.args, "downKB", 0), 0, 1000000);
    const int upKB = ClampInt(ArgInt(job.args, "upKB", 0), 0, 1000000);
    if (exe.empty()) {
      out["error"] = "no program was named";
    } else {
      const bool stored = b.editConfig([&](Config& cfg) {
        cfg.rules[exe].downKB = downKB;
        cfg.rules[exe].upKB = upKB;
      });
      const nlohmann::json now = SettingsJson(b);
      const auto& rules = now["rules"];
      const int gotDown = rules.contains(exe) ? rules[exe].value("downKB", 0) : 0;
      const int gotUp = rules.contains(exe) ? rules[exe].value("upKB", 0) : 0;
      out["ok"] = stored && gotDown == downKB && gotUp == upKB;
      out["state"] = nlohmann::json{{"exe", exe}, {"downKB", gotDown}, {"upKB", gotUp}};
      if (!out["ok"].get<bool>()) out["error"] = "the limit did not save";
    }
  } else if (job.cmd == "app.priority") {
    // 0 Critical, 1 High, 2 Normal, 3 Low. A program at Normal is not stored at
    // all, so the read-back for one that was never given a level is Normal.
    const std::string exe = ArgStr(job.args, "exe");
    const int level = ClampInt(ArgInt(job.args, "level", 2), 0, 3);
    if (exe.empty()) {
      out["error"] = "no program was named";
    } else {
      const bool stored = b.editConfig([&](Config& cfg) { cfg.prio[exe] = level; });
      const nlohmann::json now = SettingsJson(b);
      const auto& levels = now["prio"]["levels"];
      const int got = levels.contains(exe) ? levels[exe].get<int>() : 2;
      out["ok"] = stored && got == level;
      out["state"] = nlohmann::json{{"exe", exe}, {"level", got}};
      if (!out["ok"].get<bool>()) out["error"] = "the priority did not save";
    }
  } else if (job.cmd == "prio.on" || job.cmd == "prio.off") {
    // The switch that makes a level do anything: a level set while shaping is
    // off would be a control that half works, so the page has both.
    const bool want = job.cmd == "prio.on";
    const bool stored = b.editConfig([&](Config& cfg) { cfg.prioOn = want; });
    const nlohmann::json now = SettingsJson(b);
    const bool got = now["prio"].value("on", false);
    out["ok"] = stored && got == want;
    out["state"] = nlohmann::json{{"prio", got}};
    if (!out["ok"].get<bool>()) out["error"] = "the switch did not save";
  } else if (job.cmd == "quota.add") {
    const std::string app = ArgStr(job.args, "app", "*");
    const int mb = ArgInt(job.args, "limitMB", 0);
    const int action = ClampInt(ArgInt(job.args, "action", 2), 0, 2);  // 0 notify, 1 throttle, 2 block
    const int period = ClampInt(ArgInt(job.args, "period", 2), 0, 2);  // 0 day, 1 week, 2 month
    const int dir = ClampInt(ArgInt(job.args, "dir", 0), 0, 2);        // 0 both, 1 down, 2 up
    const int resetHour = ClampInt(ArgInt(job.args, "resetHour", 0), 0, 23);
    // A day past the 28th is the 28th: a monthly quota that only resets in some
    // months is worse than one that resets a little early.
    const int resetDay = ClampInt(ArgInt(job.args, "resetDay", 1), 1, 28);
    const int throttleKBps = ClampInt(ArgInt(job.args, "throttleKBps", 64), 8, 1000000);
    if (mb <= 0) {
      out["error"] = "no limit was given";
    } else {
      std::string id;
      const bool stored = b.editConfig([&](Config& cfg) {
        // An id nothing else is using, so a quota added twice is two quotas and
        // the usage counted for the first one is never handed to the second.
        for (int n = 1;; ++n) {
          id = "q" + std::to_string(n);
          bool taken = false;
          for (const auto& d : cfg.quotas) {
            if (d.id == id) {
              taken = true;
              break;
            }
          }
          if (!taken) break;
        }
        quota::Def d;
        d.id = id;
        d.app = app.empty() ? "*" : app;
        d.limitBytes = (uint64_t)mb * 1024ull * 1024ull;
        d.dir = dir;
        d.period = period;
        d.resetDay = resetDay;
        d.resetHour = resetHour;
        d.action = action;
        d.throttleBps = action == 1 ? (uint64_t)throttleKBps * 1024ull : 0;
        cfg.quotas.push_back(d);
      });
      const uint64_t want = (uint64_t)mb * 1024ull * 1024ull;
      const nlohmann::json now = SettingsJson(b);
      bool found = false;
      uint64_t limit = 0;
      std::string gotApp;
      for (const auto& q : now["quotas"]) {
        if (q.value("id", std::string()) != id) continue;
        found = true;
        limit = q.value("limitBytes", (uint64_t)0);
        gotApp = q.value("app", std::string());
      }
      out["ok"] = stored && found && limit == want;
      out["state"] = nlohmann::json{{"id", id}, {"app", gotApp}, {"limitBytes", limit}};
      if (!out["ok"].get<bool>()) out["error"] = "the quota did not save";
    }
  } else if (job.cmd == "quota.remove") {
    // Removing the definition is the whole removal: the tracker rebuilds itself
    // from this list every tick, so the usage record and the warning state go
    // with it, and the file it saves next no longer names a quota nobody has.
    const std::string id = ArgStr(job.args, "id");
    if (id.empty()) {
      out["error"] = "no quota was named";
    } else {
      const bool stored = b.editConfig([&](Config& cfg) {
        for (auto it = cfg.quotas.begin(); it != cfg.quotas.end(); ++it) {
          if (it->id != id) continue;
          cfg.quotas.erase(it);
          break;
        }
      });
      const nlohmann::json now = SettingsJson(b);
      bool still = false;
      for (const auto& q : now["quotas"]) {
        if (q.value("id", std::string()) == id) still = true;
      }
      out["ok"] = stored && !still;
      out["state"] = nlohmann::json{{"id", id}, {"removed", !still}};
      if (!out["ok"].get<bool>()) out["error"] = "the quota is still there";
    }
  } else if (job.cmd == "quota.topup") {
    // A top-up raises the limit for the period it was bought in, which is what
    // extraBytes means to the tracker: it clears when the period rolls.
    const std::string id = ArgStr(job.args, "id");
    const int mb = ArgInt(job.args, "mb", 0);
    if (id.empty() || mb <= 0) {
      out["error"] = "no quota or no amount was named";
    } else {
      bool found = false;
      uint64_t extra = 0;
      const bool stored = b.editConfig([&](Config& cfg) {
        for (auto& d : cfg.quotas) {
          if (d.id != id) continue;
          d.extraBytes += (uint64_t)mb * 1024ull * 1024ull;
          extra = d.extraBytes;
          found = true;
          break;
        }
      });
      out["ok"] = stored && found;
      out["state"] = nlohmann::json{{"id", id}, {"extraBytes", extra}};
      if (!out["ok"].get<bool>()) out["error"] = "no quota has that id";
    }
  } else if (job.cmd == "quota.reset") {
    // The same reset the app's own window calls, so the count goes back to zero
    // where the tracker keeps it rather than in a copy the page made up.
    const std::string id = ArgStr(job.args, "id");
    if (id.empty()) {
      out["error"] = "no quota was named";
    } else {
      b.resetQuota(id);
      out["ok"] = true;
      out["state"] = nlohmann::json{{"id", id}};
    }
  } else if (job.cmd == "saver.on" || job.cmd == "saver.off") {
    // Save Mode, in the mode the page picked. The switch is never restored as
    // on: the config load turns it off every launch, so it is only ever the
    // person who turns it on.
    const bool want = job.cmd == "saver.on";
    const int mode = ArgInt(job.args, "mode", -1);  // 0 soft, 1 choke
    const int slowKB = ClampInt(ArgInt(job.args, "slowKB", 64), 8, 1024);
    const bool stored = b.editConfig([&](Config& cfg) {
      cfg.saverOn = want;
      if (mode == 0 || mode == 1) cfg.saverMode = mode;
      cfg.saverSlowKB = slowKB;
    });
    const nlohmann::json now = SettingsJson(b);
    const bool got = now["saver"].value("on", false);
    out["ok"] = stored && got == want;
    out["state"] = now["saver"];
    if (!out["ok"].get<bool>()) out["error"] = "Save Mode did not take the switch";
  } else if (job.cmd == "saver.keep") {
    // The exempt list, on the list that belongs to the mode in use: Soft keeps
    // programs at the slow rate, Choke lets them through entirely, and the
    // app's own window keeps them apart. `mode` says which list, and it falls
    // back to the mode the config is in now.
    const std::string exe = ArgStr(job.args, "exe");
    const bool on = ArgBool(job.args, "on", true);
    const int mode = ArgInt(job.args, "mode", -1);
    if (exe.empty()) {
      out["error"] = "no program was named";
    } else {
      const bool stored = b.editConfig([&](Config& cfg) {
        const int m = (mode == 0 || mode == 1) ? mode : (cfg.saverMode == 1 ? 1 : 0);
        std::vector<std::string>& list = (m == 1) ? cfg.chokeKeep : cfg.saverKeep;
        auto it = std::find(list.begin(), list.end(), exe);
        if (on && it == list.end()) list.push_back(exe);
        if (!on && it != list.end()) list.erase(it);
      });
      const nlohmann::json now = SettingsJson(b);
      const int m = (mode == 0 || mode == 1) ? mode : (now["saver"].value("mode", 0) == 1 ? 1 : 0);
      const nlohmann::json& list = (m == 1) ? now["saver"]["chokeKeep"] : now["saver"]["keep"];
      bool there = false;
      for (const auto& k : list) {
        if (k.is_string() && k.get<std::string>() == exe) there = true;
      }
      out["ok"] = stored && there == on;
      out["state"] = nlohmann::json{{"exe", exe}, {"on", there}, {"mode", m}};
      if (!out["ok"].get<bool>()) out["error"] = "the list did not save";
    }
  } else if (job.cmd == "guard.on" || job.cmd == "guard.off") {
    const bool want = job.cmd == "guard.on";
    const bool stored = b.editConfig([&](Config& cfg) { cfg.pingGuard = want; });
    const nlohmann::json now = SettingsJson(b);
    const bool got = now["guard"].value("on", false);
    out["ok"] = stored && got == want;
    out["state"] = nlohmann::json{{"guard", got}};
    if (!out["ok"].get<bool>()) out["error"] = "the switch did not save";
  } else if (job.cmd == "panic.on" || job.cmd == "panic.off") {
    // Panic Mute is the engine's own flag, not a saved setting: it goes through
    // the same call the tray menu uses and is read back from the engine.
    const bool want = job.cmd == "panic.on";
    b.setPanic(want);
    const bool got = b.panic();
    out["ok"] = got == want;
    out["state"] = nlohmann::json{{"panic", got}};
    if (!out["ok"].get<bool>()) out["error"] = "the engine did not take it";
  } else if (job.cmd == "osd.on" || job.cmd == "osd.off") {
    // The OSD settings the page can honestly set. The live preview and the setup
    // wizard stay in the built-in window, which the page reaches with
    // app.builtin: a page cannot draw a strip over a real screen.
    const bool want = job.cmd == "osd.on";
    const int mask = ArgInt(job.args, "mask", -1);
    const int corner = ArgInt(job.args, "corner", -1);
    const int theme = ArgInt(job.args, "theme", -1);
    const bool stored = b.editConfig([&](Config& cfg) {
      cfg.osd = want;
      if (mask >= 0) cfg.osdMask = ClampInt(mask, 0, 127);
      if (corner >= 0) cfg.osdCorner = ClampInt(corner, 0, 3);
      if (theme >= 0) cfg.osdTheme = ClampInt(theme, 0, 3);
    });
    const nlohmann::json now = SettingsJson(b);
    const bool got = now["osd"].value("on", false);
    out["ok"] = stored && got == want;
    out["state"] = now["osd"];
    if (!out["ok"].get<bool>()) out["error"] = "the OSD switch did not save";
  } else {
    out["error"] = "unknown command";
  }
  return out.dump();
}

void PostReply(const std::string& json) {
  if (!g_hwnd) return;
  auto* copy = new std::string(json);
  if (!PostMessageW(g_hwnd, kReplyMessage, 0, (LPARAM)copy)) delete copy;
}

void CommandLoop(Backend* backend) {
  for (;;) {
    CommandJob job;
    {
      std::unique_lock<std::mutex> lk(g_cmdMu);
      g_cmdCv.wait(lk, [] { return g_cmdStop || !g_cmds.empty(); });
      if (g_cmdStop && g_cmds.empty()) return;
      job = g_cmds.front();
      g_cmds.pop_front();
    }
    // Outside the lock and off the window thread: a slow engine answer delays
    // only this thread, never the page's frame or the window's message loop.
    LogLine("cmd begin: " + job.cmd + " id=" + job.id);
    const std::string reply = RunCommand(*backend, job);
    LogCommand(job, reply);
    PostReply(reply);
  }
}

void QueueCommand(const std::string& json) {
  nlohmann::json in = nlohmann::json::parse(json, nullptr, false);
  if (in.is_discarded() || !in.is_object()) return;
  CommandJob job;
  job.id = in.value("id", std::string());
  job.cmd = in.value("cmd", std::string());
  job.arg = in.value("arg", std::string());
  job.on = in.value("on", false);
  job.args = in;
  if (job.cmd.empty()) return;
  {
    std::lock_guard<std::mutex> lk(g_cmdMu);
    g_cmds.push_back(job);
  }
  g_cmdCv.notify_one();
}

void Resize() {
  if (!g_controller || !g_hwnd) return;
  RECT rc{};
  GetClientRect(g_hwnd, &rc);
  g_controller->put_Bounds(rc);
}

// The browser is a separate set of processes, and the whole point of hiding the
// window is to stop paying for them: the controller is closed and the page ends,
// which returns its memory to the OS instead of parking it behind a hidden
// window. The engine is untouched by any of this - it lives in the service and
// the feed keeps its connection - so shaping carries on while the window is gone.
void StopWebView(const char* why) {
  if (!g_controller) return;
  // The snapshot timer only feeds the page, so it stops with it. The engine's
  // own connection is on the feed's thread and is not touched here.
  if (g_hwnd) KillTimer(g_hwnd, kSnapTimer);
  LogLine(std::string("webview stopped: ") + why);
  g_controller->Close();
  g_controller.Reset();
}

// Filled in by RunWebUiWindow: creates the environment, the controller and the
// page. Called once at start and again every time the window comes back.
std::function<void()> g_startWebView;

void CloseWebView() {
  if (g_closed) return;
  g_closed = true;
  if (g_controller) {
    g_controller->Close();  // ends the page, its timers and its frame loop
    g_controller.Reset();
  }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_GETMINMAXINFO: {
      // The page is laid out for a window, not a postcard: below this the cards
      // overlap and the numbers wrap mid-figure. A 1366x768 laptop at 150%
      // scaling gives about 910x512 of usable width, so the floor is what that
      // screen can actually give.
      auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
      const UINT dpi = GetDpiForWindow(hwnd);
      mm->ptMinTrackSize.x = MulDiv(880, (int)dpi, 96);
      mm->ptMinTrackSize.y = MulDiv(600, (int)dpi, 96);
      return 0;
    }
    case WM_SIZE:
      // Minimised puts the window away the same way closing it does: the page
      // and the browser go, the app and the engine stay. The tray brings it
      // back, exactly as it does for the built-in window.
      if (wp == SIZE_MINIMIZED) {
        HideWebUi();
      } else if (g_controller) {
        Resize();
      }
      return 0;
    case WM_SHOWWINDOW:
      // Shown again after being hidden: the page is built fresh, and the UI
      // restores the screen and the scroll it was left on.
      if (!wp) StopWebView("window hidden");
      if (wp && !g_controller && g_startWebView) {
        LogLine("window shown: starting the browser again");
        g_startWebView();
        SetTimer(g_hwnd, kSnapTimer, kSnapEveryMs, nullptr);
      }
      return 0;
    case WM_TIMER:
      // The frame the page reads. Delivered by the app's own message loop, so
      // the page keeps being fed while the tray, the timers, the hotkeys and
      // the OSD run underneath it.
      if (wp == kSnapTimer) {
        if (g_tick) g_tick();
        return 0;
      }
      break;
    case kReplyMessage: {
      // Handed to the page from the window thread, which is where WebView2
      // expects to be called.
      std::unique_ptr<std::string> reply(reinterpret_cast<std::string*>(lp));
      if (reply && g_controller) {
        ComPtr<ICoreWebView2> web;
        if (SUCCEEDED(g_controller->get_CoreWebView2(&web)) && web) {
          web->PostWebMessageAsJson(std::wstring(reply->begin(), reply->end()).c_str());
        }
      }
      return 0;
    }
    case WM_CLOSE:
      // Closing the window puts it away; it does not end the app. The tray's
      // Quit is the way out, in both builds.
      HideWebUi();
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

// The page's command path without a page: the same parse and the same handler
// the window thread runs, called straight through. It exists so a run can prove
// that a command changes the engine and reads back, not just that it compiles.
std::string RunCommandJson(Backend& backend, const std::string& message) {
  nlohmann::json in = nlohmann::json::parse(message, nullptr, false);
  if (in.is_discarded() || !in.is_object()) {
    return nlohmann::json{{"id", ""}, {"ok", false}, {"error", "not a command"}}.dump();
  }
  CommandJob job;
  job.id = in.value("id", std::string());
  job.cmd = in.value("cmd", std::string());
  job.arg = in.value("arg", std::string());
  job.on = in.value("on", false);
  job.args = in;
  if (job.cmd.empty()) {
    return nlohmann::json{{"id", job.id}, {"ok", false}, {"error", "no command was named"}}.dump();
  }
  return RunCommand(backend, job);
}

// Runs once a second on the window thread. It never blocks: the probe's answer
// arrives on its own callback, and the decision is taken from what the answers
// said, not from waiting for one.
void CheckPageAlive() {
  if (g_pageReady.load() || g_pageFailed.load() || !g_pageAt) return;
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG waited = now - g_pageAt;
  if (waited < 2000) return;
  ComPtr<ICoreWebView2> web;
  if (g_controller && SUCCEEDED(g_controller->get_CoreWebView2(&web)) && web) {
    web->ExecuteScript(
        L"(function(){try{var r=document.getElementById('root');"
        L"return !!(r&&r.children&&r.children.length>0);}catch(e){return false;}})()",
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [](HRESULT hr, LPCWSTR result) -> HRESULT {
              if (SUCCEEDED(hr) && result) {
                const std::wstring said(result);
                if (said == L"true") {
                  if (!g_pageReady.load()) LogLine("page drew its first screen");
                  g_pageReady.store(true);
                } else {
                  g_probeEmpty.fetch_add(1);
                }
              }
              return S_OK;
            })
            .Get());
  }
  if (waited >= kPageGraceMs && g_probeEmpty.load() >= kProbeEmptyLimit) {
    // Said once, in the log and in a file beside the config, so a screenshot of
    // a dead window is never the only evidence of what happened.
    LogLine("page never drew anything after " + std::to_string(kPageGraceMs / 1000) +
            "s; falling back to the built-in window");
    const wchar_t* appData = _wgetenv(L"APPDATA");
    const std::filesystem::path marker =
        std::filesystem::path(appData ? appData : L".") / L"FlowLock" / L"webui-fallback.txt";
    std::error_code ec;
    std::filesystem::create_directories(marker.parent_path(), ec);
    std::ofstream(marker) << "the page loaded but never drew anything; FlowLock switched to the built-in window\n";
    g_pageFailed.store(true);
  }
}

bool WebUiPageFailed() { return g_pageFailed.load(); }

void WebUiLog(const std::string& what) {
  OpenLog();
  LogLine(what);
}

bool StartWebUi(HINSTANCE instance, Backend& backend, const std::wstring& distDir,
                std::function<bool(std::string&)> startEngine, std::string* err) {
  g_startEngine = std::move(startEngine);
  // The engine's own start path reports each step through this writer, so a
  // machine with no console still gets a log line naming the last step that ran
  // before a fast-fail.
  g_engineStartTrace = [](const char* what) { LogLine(std::string("engine ") + what); };
  // The window reads one frame a second from this engine, and the frame is
  // pumped by this window's own timer, which the app's message loop delivers.
  g_backend = &backend;
  g_tick = [&backend] {
    // A heartbeat around the frame, because the app dying with no line at all
    // says nothing about where. The first ten ticks are logged, then every
    // thirtieth, so the log stays readable over a long run.
    static unsigned long long ticks = 0;
    ++ticks;
    const bool say = ticks <= 10 || ticks % 30 == 0;
    // One line each time the page opens or drops the feed. A page that says it
    // is not connected is either a page with no socket or a frame saying so, and
    // this is the one place that tells them apart.
    {
      static int lastClients = -1;
      const int now = g_feed.clients();
      if (now != lastClients) {
        lastClients = now;
        LogLine("feed clients: " + std::to_string(now));
      }
    }
    if (say) LogLine("tick " + std::to_string(ticks) + " begin");
    PumpSnapshots(&backend);
    if (say) LogLine("tick " + std::to_string(ticks) + " end");
    CheckPageAlive();
  };
  OpenLog();
  LogLine("--- FlowLock web UI ---");
  LogLine("build: " + std::string(FLOWLOCK_VERSION));
  LogLine("log: " + WideToUtf8(g_logPath.wstring()));
  // A job object with KILL_ON_JOB_CLOSE: WebView2's browser process is created
  // by this process, so it and its children join the job, and when this process
  // ends the whole tree goes with it. No msedgewebview2.exe is left behind.
  HANDLE job = CreateJobObjectW(nullptr, nullptr);
  if (job) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
    AssignProcessToJobObject(job, GetCurrentProcess());
  }

  std::string feedErr;
  const bool started = g_feed.start(
      [] {
        std::lock_guard<std::mutex> lock(g_snapMu);
        return g_snap;
      },
      &feedErr);
  if (!started) {
    if (err) *err = "feed: " + feedErr;
    return false;
  }

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = WndProc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"FlowLockWebUi";
  wc.hbrBackground = CreateSolidBrush(RGB(9, 9, 11));
  RegisterClassExW(&wc);

  const UINT dpi = GetDpiForSystem();
  g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"FlowLock", WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1440, dpi, 96), MulDiv(900, dpi, 96),
                           nullptr, nullptr, instance, nullptr);
  if (g_hwnd) {
    // The title bar belongs to the window, so it is painted in the app's own
    // colour instead of the system's white. Attribute 35/36 is the Windows 11
    // caption, 20 is the immersive dark flag, and 19 is what Windows 10 used
    // for the same flag before 20H1. All best-effort: an older build keeps its
    // own bar and nothing else changes.
    const COLORREF caption = RGB(0x16, 0x11, 0x0f);
    const COLORREF captionText = RGB(0xf4, 0xef, 0xef);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(g_hwnd, 19, &dark, sizeof(dark));
    DwmSetWindowAttribute(g_hwnd, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(g_hwnd, 36, &captionText, sizeof(captionText));
  }
  if (!g_hwnd) {
    if (err) *err = "window creation failed";
    g_feed.stop();
    return false;
  }

  PumpSnapshots(&backend);
  SetTimer(g_hwnd, kSnapTimer, kSnapEveryMs, nullptr);

  // The runtime is a separate install that Windows 10 does not always carry.
  // Say so in the window rather than leaving a window with nothing in it.
  LPWSTR runtimeVersion = nullptr;
  const HRESULT versionHr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &runtimeVersion);
  LogLine("webview2 runtime: " +
          (SUCCEEDED(versionHr) && runtimeVersion ? WideToUtf8(runtimeVersion) : std::string("NOT FOUND")) +
          " hr=" + std::to_string((long)versionHr));
  if (runtimeVersion) CoTaskMemFree(runtimeVersion);
  if (FAILED(versionHr)) {
    // No window content is possible without the runtime, so this one is a box:
    // it is the only way to say it before the window closes.
    MessageBoxW(g_hwnd,
                L"This build shows its interface with the Microsoft Edge WebView2 runtime, which is a free "
                L"Microsoft install and is not on every Windows machine.\n\n"
                L"Install it once from:\n"
                L"https://go.microsoft.com/fwlink/p/?LinkId=2124703\n\n"
                L"Then open FlowLock again. Nothing else is missing and your settings are untouched.",
                L"FlowLock needs the WebView2 runtime", MB_ICONWARNING | MB_OK);
    if (err) *err = "WebView2 runtime not found";
    g_feed.stop();
    return false;
  }
  g_cmdThread = std::thread(CommandLoop, &backend);

  ShowWindow(g_hwnd, SW_SHOW);

  // WebView2's own data folder is per-user, in %LOCALAPPDATA%\FlowLock\WebView2.
  // It used to sit inside the install directory, which is under Program Files
  // for an installed copy and is not writable by the user running the app - the
  // browser then refused to start and the window had nothing to show. Nothing
  // the app writes at run time belongs in the install folder: the config is in
  // %APPDATA%\FlowLock and the log falls back to %LOCALAPPDATA%\FlowLock when
  // the exe folder is not writable.
  const std::wstring userData = UserDataDir();
  std::error_code dataEc;
  if (!userData.empty()) std::filesystem::create_directories(userData, dataEc);
  const bool dataOk = !userData.empty() && !dataEc && std::filesystem::is_directory(userData);
  LogLine("webview2 data folder: " + WideToUtf8(userData) + (dataOk ? " (ready)" : " (COULD NOT CREATE)"));
  if (!dataOk) {
    MessageBoxW(g_hwnd,
                (L"FlowLock could not create its browser data folder at:\n\n" + userData +
                 L"\n\n" + std::wstring(dataEc ? L"Windows said: " : L"") +
                 (dataEc ? Widen(dataEc.message()) : L"the path is empty") +
                 L"\n\nThat folder has to be writable by your Windows account. Fix the permissions on "
                 L"%LOCALAPPDATA%\\FlowLock, or free up space on that drive, then open FlowLock again.")
                    .c_str(),
                L"FlowLock could not start its browser", MB_ICONWARNING | MB_OK);
    if (err) *err = "WebView2 data folder could not be created";
    g_feed.stop();
    return false;
  }
  const std::wstring bundled = BundledRuntime();
  LogLine(std::string("bundled runtime: ") +
          (bundled.empty() ? "none (using the installed Evergreen runtime)" : WideToUtf8(bundled)));
  // bundled by value: this lambda is stored in a global and can run after this
  // function has returned, so a reference to a local here would outlive it.
  g_startWebView = [distDir, userData, bundled, err]() {
    // The page's own debugger, for the click test. A build without
    // -DFLOWLOCK_WEBUI_DEBUGGER=ON does not contain this block at all, so no
    // shipped binary can open a debug port whatever the machine it runs on is
    // set to. The test job is the only thing that turns it on.
    ComPtr<CoreWebView2EnvironmentOptions> options;
#if defined(FLOWLOCK_WEBUI_DEBUGGER)
    {
      const std::wstring args = L"--remote-debugging-port=9222 --remote-allow-origins=*";
      options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
      if (options) options->put_AdditionalBrowserArguments(args.c_str());
      LogLine("webview2 debugger: " + WideToUtf8(args));
    }
#endif
    HRESULT envHr = CreateCoreWebView2EnvironmentWithOptions(
      bundled.empty() ? nullptr : bundled.c_str(), userData.c_str(), options.Get(),
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [distDir](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(result) || !env) return result;
            env->CreateCoreWebView2Controller(
                g_hwnd,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                    [distDir](HRESULT r2, ICoreWebView2Controller* controller) -> HRESULT {
                      if (FAILED(r2) || !controller) return r2;
                      g_controller = controller;
                      // The first frame is the app's own ink, not the browser's
                      // default: the window never shows a black or white flash
                      // while the page is still loading.
                      {
                        ComPtr<ICoreWebView2Controller2> c2;
                        if (SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(&c2))) && c2) {
                          const COREWEBVIEW2_COLOR ink{255, 0x16, 0x11, 0x0f};  // A, R, G, B
                          c2->put_DefaultBackgroundColor(ink);
                        }
                      }
                      ComPtr<ICoreWebView2> web;
                      if (FAILED(controller->get_CoreWebView2(&web))) return E_FAIL;
                      const std::wstring boot = BootScript(g_feed.port(), g_feed.token());
                      web->AddScriptToExecuteOnDocumentCreated(boot.c_str(), nullptr);
                      // The page may post one command at a time. It is queued
                      // here and answered with an ACK once the engine has
                      // answered, never before.
                      web->add_WebMessageReceived(
                          Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                              [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                LPWSTR raw = nullptr;
                                if (FAILED(args->get_WebMessageAsJson(&raw)) || !raw) return S_OK;
                                const std::string json = WideToUtf8(raw);
                                CoTaskMemFree(raw);
                                // The page's own errors are logged, never run.
                                const auto parsed = nlohmann::json::parse(json, nullptr, false);
                                if (!parsed.is_discarded() && parsed.is_object() &&
                                    parsed.value("type", std::string()) == "console") {
                                  LogLine("js " + parsed.value("text", std::string()));
                                  return S_OK;
                                }
                                QueueCommand(json);
                                return S_OK;
                              })
                              .Get(),
                          nullptr);
                      Resize();
                      controller->put_IsVisible(TRUE);

                      const std::wstring indexPath = distDir + L"\\index.html";
                      const bool indexThere = std::filesystem::exists(indexPath);
                      LogLine("ui-web folder: " + WideToUtf8(distDir));
                      LogLine(std::string("index.html ") + (indexThere ? "found" : "MISSING") + ": " +
                              WideToUtf8(indexPath));
                      if (!indexThere) {
                        ShowTextWindow(
                            L"FlowLock could not find its page.",
                            (L"Looked in:\n\n" + indexPath +
                             L"\n\nThat folder ships beside FlowLock.exe. Re-unzip the whole folder and "
                             L"run FlowLock.exe from inside it.")
                                .c_str());
                        return S_OK;
                      }

                      // The page is served from a virtual host, so it is a real
                      // https origin: its ES modules load, which they do not from
                      // file:// (Chromium blocks module scripts there, and the
                      // page comes up blank with nothing in the window). The
                      // folder path has to be absolute, which it is - it is built
                      // from the module directory, not the working directory.
                      ComPtr<ICoreWebView2_3> web3;
                      bool mapped = false;
                      if (SUCCEEDED(web.As(&web3)) && web3) {
                        mapped = SUCCEEDED(web3->SetVirtualHostNameToFolderMapping(
                            L"flowlock.local", distDir.c_str(),
                            COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW));
                      }
                      LogLine(std::string("virtual host: ") +
                              (mapped ? "flowlock.local -> ui-web" : "unavailable, using file://"));

                      EventRegistrationToken token{};
                      web->add_NavigationStarting(
                          Callback<ICoreWebView2NavigationStartingEventHandler>(
                              [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
                                LPWSTR uri = nullptr;
                                if (SUCCEEDED(a->get_Uri(&uri)) && uri) {
                                  const std::wstring u(uri);
                                  CoTaskMemFree(uri);
                                  LogLine("nav starting: " + WideToUtf8(u));
                                  // The window is the app. Anything that is not
                                  // its own page is opened in his browser
                                  // instead of replacing the interface, so a
                                  // link in the page can never turn the app
                                  // into a browser with our chrome around it.
                                  const bool ours = u.rfind(L"https://flowlock.local/", 0) == 0 ||
                                                    u.rfind(L"file:///", 0) == 0;
                                  if (!ours) {
                                    a->put_Cancel(TRUE);
                                    ShellExecuteW(g_hwnd, L"open", u.c_str(), nullptr, nullptr,
                                                  SW_SHOWNORMAL);
                                  }
                                }
                                return S_OK;
                              })
                              .Get(),
                          &token);
                      web->add_NavigationCompleted(
                          Callback<ICoreWebView2NavigationCompletedEventHandler>(
                              [](ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT {
                                BOOL ok = FALSE;
                                a->get_IsSuccess(&ok);
                                COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                                a->get_WebErrorStatus(&status);
                                LogLine(std::string("nav completed: ") + (ok ? "ok" : "FAILED") +
                                        " status=" + std::to_string((int)status));
                                if (!ok) ShowPageError(sender, (int)status);
                                return S_OK;
                              })
                              .Get(),
                          &token);
                      web->add_ProcessFailed(
                          Callback<ICoreWebView2ProcessFailedEventHandler>(
                              [](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* a) -> HRESULT {
                                COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
                                a->get_ProcessFailedKind(&kind);
                                LogLine("process failed: kind=" + std::to_string((int)kind));
                                return S_OK;
                              })
                              .Get(),
                          &token);

                      const std::wstring url = mapped ? L"https://flowlock.local/index.html" : FileUrl(indexPath);
                      LogLine("navigate: " + WideToUtf8(url));
                      g_pageAt = GetTickCount64();
                      web->Navigate(url.c_str());
                      return S_OK;
                    })
                    .Get());
            return S_OK;
          })
          .Get());

  if (FAILED(envHr)) {
    LogLine("environment creation failed hr=" + std::to_string((long)envHr));
    ShowTextWindow(L"FlowLock could not start its browser.",
                   (L"WebView2 is installed but the window could not be created (error " +
                    std::to_wstring((long)envHr) +
                    L").\n\nThe log beside FlowLock.exe has the details. Repairing the WebView2 runtime "
                    L"from Microsoft usually fixes this.")
                       .c_str());
    if (err) *err = "WebView2 environment failed";
    // The window stays up with the message in it; closing it ends the run.
  }
  };
  g_startWebView();
  g_webStarted = true;
  return true;
}

bool WebUiStarted() { return g_webStarted; }

void ShowWebUi() {
  if (!g_hwnd) return;
  // Showing the window is what restarts the page: the WndProc's WM_SHOWWINDOW
  // builds the browser again when it is gone, so one path does both.
  ShowWindow(g_hwnd, SW_SHOW);
  SetForegroundWindow(g_hwnd);
  SetTimer(g_hwnd, kSnapTimer, kSnapEveryMs, nullptr);
}

void HideWebUi() {
  if (!g_hwnd) return;
  // The page and the browser go, the app and the engine stay. The tray is what
  // brings it back, which is the same behaviour the built-in window has.
  StopWebView("window put away");
  ShowWindow(g_hwnd, SW_HIDE);
}

void StopWebUi() {
  if (!g_webStarted) return;
  g_webStarted = false;
  // Order matters: the page stops first, then the command thread, then the
  // feed, then the window. The job handle is deliberately NOT closed here: the
  // process belongs to the job, and closing the last handle to a job with
  // KILL_ON_JOB_CLOSE terminates every process in it, including this one.
  // Windows closes it when the process ends, which is when the WebView2 tree
  // should go.
  CloseWebView();
  {
    std::lock_guard<std::mutex> lk(g_cmdMu);
    g_cmdStop = true;
  }
  g_cmdCv.notify_all();
  if (g_cmdThread.joinable()) g_cmdThread.join();
  g_feed.stop();
  g_tick = nullptr;
  g_backend = nullptr;
  if (g_hwnd) {
    DestroyWindow(g_hwnd);
    g_hwnd = nullptr;
  }
}
