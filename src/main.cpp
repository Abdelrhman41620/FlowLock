#include <windows.h>
#include <shellapi.h>
#include <psapi.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
#include <string>
#include "config.h"
#include "core/engine.h"
#include "nlohmann/json.hpp"
#include "ui/app_ui.h"
#include "ui/i18n.h"
#include "ui/osd.h"
#include "ui/overlay.h"
#include "util.h"

namespace {
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_SHOWUI = WM_APP + 2;
constexpr UINT_PTR TIMER_TICK = 1;
constexpr int HOTKEY_PANIC = 1;
constexpr int HOTKEY_GAME = 2;
enum { ID_OPEN = 100, ID_PANIC, ID_QUIT, ID_GAME };

Config g_cfg;
Engine* g_eng = nullptr;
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
  if (g_ui.alive()) { g_ui.focus(); return; }
  g_ui.create(g_inst, &g_state);
}

void HideUi() {
  g_ui.destroy();
  // give the memory back: the tray-only state is what keeps FlowLock tiny
  EmptyWorkingSet(GetCurrentProcess());
}

void TogglePanic() {
  bool on = !g_eng->panic();
  g_eng->setPanic(on);
  int lang;
  {
    std::lock_guard<std::mutex> lk(g_cfg.m);
    lang = g_cfg.lang;
  }
  (void)lang;
  Notify(L"FlowLock", on ? L"Panic Mute ON: non-game traffic blocked" : L"Panic Mute OFF");
}

// A small machine-readable state file, so what the app thinks can be checked from
// outside (tests, support, a screenshot run) without reading the interface.
void WriteStatus(Config& cfg, Engine& eng, bool engineOk) {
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
  j["engineOk"] = engineOk;
  j["detectedGame"] = eng.detectedGame();
  j["detectedForeground"] = eng.detectedForeground();
  j["launcher"] = eng.launcherRunning();
  j["gameMode"] = eng.engaged();
  j["engagedGame"] = eng.engagedGame();
  j["blockedApps"] = eng.blockedApps();
  j["throttledApps"] = eng.throttledApps();
  j["pingMs"] = eng.pingMs();
  j["downBps"] = eng.totalDownBps();
  j["upBps"] = eng.totalUpBps();
  j["overlayVisible"] = OverlayVisible();
  j["pid"] = (int)GetCurrentProcessId();
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    j["allowed"] = cfg.allow;
    j["strictCut"] = cfg.strictCut;
    j["overlay"] = cfg.overlay;
    j["lang"] = cfg.lang;
  }
  std::ofstream f(dir / L"status.json", std::ios::trunc);
  if (f) f << j.dump(2);
}

void ToggleGameMode() {
  if (!g_eng) return;
  if (g_eng->engaged()) {
    g_eng->disengage();
    Notify(L"FlowLock", L"Game mode off");
    return;
  }
  std::string det = g_eng->detectedGame();
  if (det.empty()) {
    Notify(L"FlowLock", L"No game detected");
    return;
  }
  g_eng->engage(det);
  Notify(L"FlowLock", L"Game mode on");
}

void TrayMenu() {
  HMENU m = CreatePopupMenu();
  int lang;
  {
    std::lock_guard<std::mutex> lk(g_cfg.m);
    lang = g_cfg.lang;
  }
  AppendMenuW(m, MF_STRING, ID_OPEN, Widen(lang == 0 ? Tr("open", 0) : "Open FlowLock").c_str());
  AppendMenuW(m, MF_STRING | (g_eng->engaged() ? MF_CHECKED : 0), ID_GAME, L"Game mode (Ctrl+Alt+G)");
  AppendMenuW(m, MF_STRING | (g_eng->panic() ? MF_CHECKED : 0), ID_PANIC, L"Panic Mute (Ctrl+Alt+M)");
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
    case WM_HOTKEY:
      if (w == HOTKEY_PANIC) TogglePanic();
      else if (w == HOTKEY_GAME) ToggleGameMode();
      return 0;
    case WM_TIMER:
      if (w == TIMER_TICK) {
        OsdTick(g_inst, g_cfg, *g_eng);
        OverlayTick(g_inst, g_cfg, *g_eng);
        if (g_eng) WriteStatus(g_cfg, *g_eng, true);
        if (g_cfg.dirty) g_cfg.save();
      }
      return 0;
    case WM_ENDSESSION:
      if (w) { g_cfg.save(); }
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
  g_inst = inst;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\FlowLockSingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    HWND other = FindWindowW(L"FlowLockTrayWnd", nullptr);
    if (other) PostMessageW(other, WM_SHOWUI, 0, 0);
    return 0;
  }
  bool startInTray = std::wstring(cmdLine ? cmdLine : L"").find(L"--tray") != std::wstring::npos;

  g_cfg.load();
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
  }
  Engine engine(g_cfg);
  g_eng = &engine;
  g_state.cfg = &g_cfg;
  g_state.eng = &engine;
  g_state.engineOk = engine.start(g_state.engineErr);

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

  if (!startInTray || !g_state.engineOk) ShowUi();
  else EmptyWorkingSet(GetCurrentProcess());

  bool quit = false;
  while (!quit) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) { quit = true; break; }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (quit) break;
    if (g_ui.alive()) {
      if (g_ui.wantsClose()) HideUi();
      else g_ui.frame();
    } else {
      MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT);
    }
  }

  g_ui.destroy();
  OsdShutdown();
  OverlayShutdown();
  UnregisterHotKey(g_tray, HOTKEY_PANIC);
  UnregisterHotKey(g_tray, HOTKEY_GAME);
  KillTimer(g_tray, TIMER_TICK);
  Shell_NotifyIconW(NIM_DELETE, &g_nid);
  engine.stop();
  g_cfg.save();
  if (mutex) CloseHandle(mutex);
  return 0;
}
