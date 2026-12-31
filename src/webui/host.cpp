#include "webui/host.h"

#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <functional>
#include <wrl.h>

#include <WebView2.h>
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

#include "backend.h"
#include "core/snapshotjson.h"
#include "core/websocket.h"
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
      json = doc.dump();
    }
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
  // Only app.rule uses these: the program's exe name and the state asked for.
  std::string arg;
  bool on = false;
};

std::mutex g_cmdMu;
std::condition_variable g_cmdCv;
std::deque<CommandJob> g_cmds;
bool g_cmdStop = false;
std::thread g_cmdThread;

std::string WideToUtf8(const std::wstring& w) {
  if (w.empty()) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string out((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out.data(), n, nullptr, nullptr);
  return out;
}

// One line per command in %APPDATA%\FlowLock\webui.log: what the page asked,
// what the engine answered, and when. The engine has no line of its own for an
// engage, so this is the record a real run is checked against.
void LogCommand(const CommandJob& job, const std::string& reply) {
  LogLine("cmd=" + job.cmd + " id=" + job.id + " reply=" + reply);
}

// The only commands that exist. Adding one here is the only way to make the
// host act on anything the page sends.
std::string RunCommand(Backend& b, const CommandJob& job) {
  nlohmann::json out{{"id", job.id}, {"ok", false}};
  if (job.cmd == "engine.start") {
    // A lifecycle action, not a network command: it starts the engine this
    // launch would have started, and reports what the engine did. The page
    // shows "starting" only when this answer says it started.
    std::string err;
    const bool started = g_startEngine ? g_startEngine(err) : false;
    out["ok"] = started;
    out["state"] = nlohmann::json{{"started", started}, {"engine", b.running()}};
    if (!started) out["error"] = err.empty() ? "the engine did not start" : err;
  } else if (job.cmd == "gameMode.on") {
    b.engage(b.detectedGame(), false);
    const bool on = b.engaged();
    out["ok"] = on;
    out["state"] = nlohmann::json{{"gameMode", on}};
    if (!on) out["error"] = "the engine did not take it";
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
  } else if (job.cmd == "app.rule") {
    // Block or unblock one program. The flag is the same one the app's own
    // switch writes, and the page does not flip anything itself: the next frame
    // carries the program's blocked state, so a rule that did not save shows as
    // not saved.
    b.setAppRule(job.arg, job.on);
    out["ok"] = true;
    out["state"] = nlohmann::json{{"exe", job.arg}, {"blocked", job.on}};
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
    case WM_SIZE:
      // Minimised is the same thing as hidden for our purposes: the window is
      // not on screen, so the browser behind it should not be running.
      if (wp == SIZE_MINIMIZED) {
        // As if it is not running at all: the page goes, the browser goes, and
        // so does this process. What keeps shaping is the engine's service,
        // which was never in this process to begin with. Opening FlowLock again
        // starts the window back up and it comes back on the tab it left.
        StopWebView("window minimised");
        LogLine("window minimised: the window process is exiting; the engine service keeps running");
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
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
      if (wp == kSnapTimer) return 0;  // handled by the owner's timer callback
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
      KillTimer(hwnd, kSnapTimer);
      CloseWebView();
      DestroyWindow(hwnd);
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

int RunWebUiWindow(HINSTANCE instance, Backend& backend, const std::wstring& distDir,
                   std::function<bool(std::string&)> startEngine, std::string* err) {
  g_startEngine = std::move(startEngine);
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
    return 1;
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
    return 1;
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
    return 1;
  }
  // The timer above is pumped by the message loop below; WM_TIMER is consumed
  // here so the snapshot thread never blocks on the window thread.
  struct TimerPump {
    static void Tick(HWND hwnd, Backend* b) { PumpSnapshots(b); }
  };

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
                 (dataEc ? std::wstring(dataEc.message().begin(), dataEc.message().end()) : L"the path is empty") +
                 L"\n\nThat folder has to be writable by your Windows account. Fix the permissions on "
                 L"%LOCALAPPDATA%\FlowLock, or free up space on that drive, then open FlowLock again.")
                    .c_str(),
                L"FlowLock could not start its browser", MB_ICONWARNING | MB_OK);
    if (err) *err = "WebView2 data folder could not be created";
    g_feed.stop();
    return 1;
  }
  const std::wstring bundled = BundledRuntime();
  LogLine(std::string("bundled runtime: ") +
          (bundled.empty() ? "none (using the installed Evergreen runtime)" : WideToUtf8(bundled)));
  g_startWebView = [distDir, userData, &bundled, err]() {
    HRESULT envHr = CreateCoreWebView2EnvironmentWithOptions(
      bundled.empty() ? nullptr : bundled.c_str(), userData.c_str(), nullptr,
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
                                  LogLine("nav starting: " + WideToUtf8(uri));
                                  CoTaskMemFree(uri);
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

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.hwnd == g_hwnd && msg.message == WM_TIMER && msg.wParam == kSnapTimer) {
      TimerPump::Tick(g_hwnd, &backend);
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  // Order matters: the page stops first, then the command thread, then the
  // feed, then the job closes with the process and takes any WebView2 process
  // with it.
  CloseWebView();
  {
    std::lock_guard<std::mutex> lk(g_cmdMu);
    g_cmdStop = true;
  }
  g_cmdCv.notify_all();
  if (g_cmdThread.joinable()) g_cmdThread.join();
  g_feed.stop();
  // The job handle is deliberately NOT closed here. The process belongs to the
  // job, and closing the last handle to a job with KILL_ON_JOB_CLOSE terminates
  // every process in it - including this one. Closing it here killed the app the
  // moment this function returned, so a page that failed to start took the whole
  // program down instead of falling back to the built-in window. Windows closes
  // the handle when the process ends, which is when the WebView2 tree should go.
  (void)job;
  return 0;
}
