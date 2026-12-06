#include "ui/osd.h"
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string>
#include "core/sensors.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "util.h"

// The in-game overlay. It draws itself with GDI into a layered, click-through,
// never-activating window that sits above the game - the same shape of window
// the Windows volume bar uses. Nothing is injected into the game, nothing hooks
// its Present, and no kernel driver is loaded to read a sensor, which is what
// keeps anti-cheat from having anything to object to.
namespace {
HWND g_osd = nullptr;
HFONT g_hero = nullptr, g_val = nullptr, g_lab = nullptr, g_name = nullptr;
int g_dpi = 96;
int g_theme = 0;
std::wstring g_pingText = L"--";
bool g_timingStarted = false;
std::string g_game;
bool g_engaged = false;
sensors::Snapshot g_snap;

int S(int v) { return (int)((double)v * g_dpi / 96.0 + 0.5); }

COLORREF C(const ImVec4& v) {
  return RGB((int)(v.x * 255 + 0.5f), (int)(v.y * 255 + 0.5f), (int)(v.z * 255 + 0.5f));
}
COLORREF Dim(const ImVec4& v, double k) { return RGB((int)(v.x * 255 * k), (int)(v.y * 255 * k), (int)(v.z * 255 * k)); }

std::wstring W(const std::string& s) { return Widen(s); }

// A value cell: small dim caption above a semibold figure. Everything is a
// number with a unit, so the overlay reads as an instrument, not a debug dump.
void Cell(HDC dc, int x, int y, int w, const wchar_t* cap, const std::wstring& val, COLORREF valCol,
          COLORREF capCol) {
  RECT r{x, y, x + w, y + S(14)};
  SelectObject(dc, g_lab);
  SetTextColor(dc, capCol);
  DrawTextW(dc, cap, -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
  RECT v{x, y + S(14), x + w, y + S(36)};
  SelectObject(dc, g_val);
  SetTextColor(dc, valCol);
  DrawTextW(dc, val.c_str(), -1, &v, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

std::wstring Num(double v, const wchar_t* unit, int dec = 0) {
  if (v < 0) return L"--";
  wchar_t b[32];
  if (dec == 0) swprintf(b, 32, L"%.0f%ls", v, unit);
  else swprintf(b, 32, L"%.*f%ls", dec, v, unit);
  return b;
}

void Paint(HWND h) {
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(h, &ps);
  RECT r;
  GetClientRect(h, &r);
  const Theme& t = GetTheme(g_theme);
  const int W = r.right, H = r.bottom;
  const int pad = S(14);
  const int heroW = S(78);

  // Panel: the theme's own card colour at high alpha, so it belongs to the app
  // without hiding the game behind it.
  HBRUSH bg = CreateSolidBrush(C(t.card));
  FillRect(dc, &r, bg);
  DeleteObject(bg);
  SetBkMode(dc, TRANSPARENT);
  // A hairline along the top edge: the same "lit from above" cue the cards use.
  HPEN line = CreatePen(PS_SOLID, 1, Dim(Mix(t.card, ImVec4(1, 1, 1, 1), 0.35f), 1.0));
  HGDIOBJ oldPen = SelectObject(dc, line);
  MoveToEx(dc, S(12), 1, nullptr);
  LineTo(dc, W - S(12), 1);
  SelectObject(dc, oldPen);
  DeleteObject(line);

  // Top strip: what game, and whether FlowLock is steering its traffic.
  RECT name{pad, S(8), W - S(70), S(24)};
  SelectObject(dc, g_name);
  SetTextColor(dc, Dim(t.dim, 1.0));
  DrawTextW(dc, W(g_game).c_str(), -1, &name, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
  {
    const wchar_t* st = g_engaged ? L"GAME MODE" : L"MONITORING";
    RECT sr{W - S(76), S(8), W - pad, S(24)};
    SetTextColor(dc, g_engaged ? C(t.good) : Dim(t.dim, 0.85));
    DrawTextW(dc, st, -1, &sr, DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
  }

  // Hero: frames per second, the number a player actually watches.
  {
    RECT hv{pad, S(26), pad + heroW, S(66)};
    SelectObject(dc, g_hero);
    SetTextColor(dc, C(t.text));
    std::wstring f = g_snap.fps >= 0 ? Num(g_snap.fps, L"") : L"--";
    DrawTextW(dc, f.c_str(), -1, &hv, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    RECT hl{pad + S(2), S(62), pad + heroW, S(76)};
    SelectObject(dc, g_lab);
    SetTextColor(dc, Dim(t.dim, 1.0));
    DrawTextW(dc, L"FPS", -1, &hl, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
  }

  // Divider between the hero and the four readings.
  {
    HPEN dv = CreatePen(PS_SOLID, 1, Dim(t.border, 1.0));
    HGDIOBJ op = SelectObject(dc, dv);
    MoveToEx(dc, pad + heroW + S(4), S(28), nullptr);
    LineTo(dc, pad + heroW + S(4), H - S(12));
    SelectObject(dc, op);
    DeleteObject(dv);
  }

  const int gx = pad + heroW + S(16);
  const int cellW = (W - gx - pad) / 2;
  const COLORREF capCol = Dim(t.dim, 0.95);
  const COLORREF valCol = C(t.text);
  Cell(dc, gx, S(26), cellW, L"CPU", Num(g_snap.cpuPct, L"%"), valCol, capCol);
  Cell(dc, gx + cellW, S(26), cellW, L"TEMP", Num(g_snap.cpuTempC, L"\u00B0", 0), valCol, capCol);
  Cell(dc, gx, S(56), cellW, L"RAM", Num(g_snap.ramPct, L"%"), valCol, capCol);
  Cell(dc, gx + cellW, S(56), cellW, L"PING", g_pingText, valCol, capCol);

  EndPaint(h, &ps);
}

LRESULT CALLBACK OsdProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: Paint(h); return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

uint32_t PidOf(const std::string& exe) {
  if (exe.empty()) return 0;
  std::wstring want = W(exe);
  uint32_t found = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 0;
  PROCESSENTRY32W pe;
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap, &pe)) {
    do {
      if (_wcsicmp(pe.szExeFile, want.c_str()) == 0) { found = pe.th32ProcessID; break; }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return found;
}

void MakeFonts() {
  if (g_hero) return;
  const wchar_t* face = L"Segoe UI";
  g_hero = CreateFontW(-S(34), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_val = CreateFontW(-S(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_lab = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_name = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

void EnsureWindow(HINSTANCE inst) {
  if (g_osd) return;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = OsdProc;
  wc.hInstance = inst;
  wc.lpszClassName = L"FlowLockOsd";
  RegisterClassExW(&wc);
  g_osd = CreateWindowExW(
      WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"FlowLockOsd",
      L"", WS_POPUP, 0, 0, S(240), S(92), nullptr, nullptr, inst, nullptr);
  if (!g_osd) return;
  g_dpi = (int)GetDpiForWindow(g_osd);
  if (g_dpi <= 0) g_dpi = 96;
  MakeFonts();
  SetLayeredWindowAttributes(g_osd, 0, 232, LWA_ALPHA);
  SetWindowRgn(g_osd, CreateRoundRectRgn(0, 0, S(240) + 1, S(92) + 1, S(16), S(16)), TRUE);
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  SetWindowPos(g_osd, HWND_TOPMOST, wa.left + S(18), wa.top + S(18), S(240), S(92),
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
}  // namespace

void OsdShutdown() {
  if (g_osd) { DestroyWindow(g_osd); g_osd = nullptr; }
  sensors::StopFrameTiming();
  g_timingStarted = false;
  HFONT* fs[4] = {&g_hero, &g_val, &g_lab, &g_name};
  for (HFONT* f : fs) { if (*f) { DeleteObject(*f); *f = nullptr; } }
}

void OsdTick(HINSTANCE inst, Config& cfg, Engine& eng) {
  bool on;
  int theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    on = cfg.osd;
    theme = cfg.theme;
  }
  if (!on) { OsdShutdown(); return; }
  EnsureWindow(inst);
  if (!g_osd) return;

  std::string det = eng.detectedGame();
  g_engaged = eng.engaged();
  if (g_engaged && !eng.engagedGame().empty()) det = eng.engagedGame();
  g_game = det;
  uint32_t pid = PidOf(det);
  sensors::SetFrameTimingPid(pid);
  if (pid && !g_timingStarted) g_timingStarted = sensors::StartFrameTiming();
  if (!pid) g_timingStarted = g_timingStarted;  // the session stays open, the pid filter goes quiet
  g_snap = sensors::Read(pid);
  g_theme = theme;
  {
    const double ping = eng.pingMs();
    wchar_t b[24];
    if (ping > 0) swprintf(b, 24, L"%.0f ms", ping);
    else wcscpy(b, L"--");
    g_pingText = b;
  }

  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  SetWindowPos(g_osd, HWND_TOPMOST, wa.left + S(18), wa.top + S(18), S(240), S(92),
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
  InvalidateRect(g_osd, nullptr, FALSE);
}
