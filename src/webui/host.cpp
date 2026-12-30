#include "webui/host.h"

#include <windows.h>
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

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

WebSocketFeed g_feed;
std::mutex g_snapMu;
std::string g_snap = "{}";
ComPtr<ICoreWebView2Controller> g_controller;
HWND g_hwnd = nullptr;
bool g_closed = false;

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
  js += L", token: L\"";
  js += std::wstring(token.begin(), token.end());
  js += L"\" };";
  return js;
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
  PWSTR p = nullptr;
  std::filesystem::path dir = L".";
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) {
    dir = std::filesystem::path(p) / L"FlowLock";
    CoTaskMemFree(p);
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  std::ofstream f(dir / L"webui.log", std::ios::app);
  if (!f) return;
  const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  f << now << " cmd=" << job.cmd << " id=" << job.id << " reply=" << reply << "\n";
}

// The only commands that exist. Adding one here is the only way to make the
// host act on anything the page sends.
std::string RunCommand(Backend& b, const CommandJob& job) {
  nlohmann::json out{{"id", job.id}, {"ok", false}};
  if (job.cmd == "gameMode.on") {
    b.engage(b.detectedGame(), false);
    const bool on = b.engaged();
    out["ok"] = on;
    out["state"] = nlohmann::json{{"gameMode", on}};
    if (!on) out["error"] = "the engine did not take it";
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
      Resize();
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

int RunWebUiWindow(HINSTANCE instance, Backend& backend, const std::wstring& distDir, std::string* err) {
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
  if (!g_hwnd) {
    if (err) *err = "window creation failed";
    g_feed.stop();
    return 1;
  }

  PumpSnapshots(&backend);
  SetTimer(g_hwnd, kSnapTimer, kSnapEveryMs, nullptr);
  // The timer above is pumped by the message loop below; WM_TIMER is consumed
  // here so the snapshot thread never blocks on the window thread.
  struct TimerPump {
    static void Tick(HWND hwnd, Backend* b) { PumpSnapshots(b); }
  };

  g_cmdThread = std::thread(CommandLoop, &backend);

  ShowWindow(g_hwnd, SW_SHOW);

  // WebView2: the user data folder sits beside the config, so a cleared install
  // leaves nothing in the user's profile.
  std::wstring userData = distDir + L"\\..\\webview2";
  const HRESULT envHr = CreateCoreWebView2EnvironmentWithOptions(
      nullptr, userData.c_str(), nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [distDir](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(result) || !env) return result;
            env->CreateCoreWebView2Controller(
                g_hwnd,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                    [distDir](HRESULT r2, ICoreWebView2Controller* controller) -> HRESULT {
                      if (FAILED(r2) || !controller) return r2;
                      g_controller = controller;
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
                                QueueCommand(WideToUtf8(raw));
                                CoTaskMemFree(raw);
                                return S_OK;
                              })
                              .Get(),
                          nullptr);
                      Resize();
                      controller->put_IsVisible(TRUE);
                      const std::wstring url = FileUrl(distDir + L"\\index.html");
                      web->Navigate(url.c_str());
                      return S_OK;
                    })
                    .Get());
            return S_OK;
          })
          .Get());

  if (FAILED(envHr)) {
    if (err) *err = "WebView2 runtime not available";
    CloseWebView();
    KillTimer(g_hwnd, kSnapTimer);
    DestroyWindow(g_hwnd);
    g_feed.stop();
    return 1;
  }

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
  if (job) CloseHandle(job);
  return 0;
}
