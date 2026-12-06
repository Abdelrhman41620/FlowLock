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
double g_pingMs = -1;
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

std::wstring Num(double v, const wchar_t* unit, int dec = 0) {
  if (v < 0) return L"--";
  wchar_t b[32];
  swprintf(b, 32, L"%.*f%ls", dec, v, unit);
  return b;
}

bool HasTemp() { return g_snap.cpuTempC > 0; }
int BarW() { return HasTemp() ? S(420) : S(350); }
int BarH() { return S(30); }

int TextW(HDC dc, HFONT f, const std::wstring& t) {
  SelectObject(dc, f);
  SIZE sz{};
  GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
  return sz.cx;
}

// One reading: dim caption then a bright figure, both vertically centred.
int Item(HDC dc, int x, int H, const wchar_t* cap, const std::wstring& val, COLORREF valCol, COLORREF capCol) {
  const int cw = TextW(dc, g_lab, cap);
  const int vw = TextW(dc, g_val, val);
  RECT cr{x, 0, x + cw, H};
  SelectObject(dc, g_lab);
  SetTextColor(dc, capCol);
  DrawTextW(dc, cap, -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  RECT vr{x + cw + S(5), 0, x + cw + S(5) + vw, H};
  SelectObject(dc, g_val);
  SetTextColor(dc, valCol);
  DrawTextW(dc, val.c_str(), -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  return x + cw + S(5) + vw;
}

void Tick(HDC dc, int x, int H) {
  HPEN dv = CreatePen(PS_SOLID, 1, RGB(0x2A, 0x33, 0x42));
  HGDIOBJ op = SelectObject(dc, dv);
  MoveToEx(dc, x, (H - S(14)) / 2, nullptr);
  LineTo(dc, x, (H + S(14)) / 2);
  SelectObject(dc, op);
  DeleteObject(dv);
}

// A slim ribbon, not a card: the Valorant minimap lives in the top-left corner,
// so the overlay stays 30px tall and out of its way.
void Paint(HWND h) {
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(h, &ps);
  RECT r;
  GetClientRect(h, &r);
  const int H = r.bottom;
  const COLORREF teal = RGB(0x2D, 0xD4, 0xBF);
  HBRUSH bg = CreateSolidBrush(RGB(0x0B, 0x0E, 0x14));
  FillRect(dc, &r, bg);
  DeleteObject(bg);
  HPEN bp = CreatePen(PS_SOLID, 1, RGB(0x2A, 0x2F, 0x3A));
  HGDIOBJ op = SelectObject(dc, bp);
  HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
  RoundRect(dc, 0, 0, r.right, r.bottom, S(12), S(12));
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(bp);
  SetBkMode(dc, TRANSPARENT);

  const COLORREF cap = RGB(0x64, 0x74, 0x8B), val = RGB(0xCB, 0xD5, 0xE1);
  int x = S(12);
  // status dot + mode
  {
    HBRUSH db = CreateSolidBrush(g_engaged ? teal : RGB(0x64, 0x74, 0x8B));
    HGDIOBJ o2 = SelectObject(dc, db);
    HPEN np = CreatePen(PS_NULL, 0, 0);
    HGDIOBJ o3 = SelectObject(dc, np);
    Ellipse(dc, x, (H - S(6)) / 2, x + S(6), (H + S(6)) / 2);
    SelectObject(dc, o3);
    SelectObject(dc, o2);
    DeleteObject(np);
    DeleteObject(db);
    x += S(6) + S(6);
    const wchar_t* m = g_engaged ? L"GAME" : L"LIVE";
    RECT mr{x, 0, x + S(34), H};
    SelectObject(dc, g_lab);
    SetTextColor(dc, g_engaged ? teal : cap);
    DrawTextW(dc, m, -1, &mr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    x += S(34) + S(8);
  }
  Tick(dc, x, H);
  x += S(10);
  // FPS, the number a player watches
  {
    std::wstring f = g_snap.fps >= 0 ? Num(g_snap.fps, L"") : L"--";
    RECT fr{x, 0, x + S(40), H};
    SelectObject(dc, g_hero);
    SetTextColor(dc, RGB(0xF8, 0xFA, 0xFC));
    DrawTextW(dc, f.c_str(), -1, &fr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    x += S(26);
    RECT lr{x, 0, x + S(24), H};
    SelectObject(dc, g_lab);
    SetTextColor(dc, cap);
    DrawTextW(dc, L"FPS", -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    x += S(24) + S(8);
  }
  Tick(dc, x, H);
  x += S(10);
  COLORREF pc = teal;
  if (g_pingMs > 100) pc = RGB(0xF4, 0x3F, 0x5E);
  else if (g_pingMs > 65) pc = RGB(0xF5, 0x9E, 0x0B);
  x = Item(dc, x, H, L"PING", g_pingText, g_pingMs > 0 ? pc : val, cap) + S(10);
  x = Item(dc, x, H, L"CPU", Num(g_snap.cpuPct, L"%"), val, cap) + S(10);
  x = Item(dc, x, H, L"RAM", Num(g_snap.ramPct, L"%"), val, cap) + S(10);
  if (HasTemp()) Item(dc, x, H, L"TEMP", Num(g_snap.cpuTempC, L"\u00B0C"), val, cap);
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
  const wchar_t* face = L"Consolas";
  g_hero = CreateFontW(-S(16), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_val = CreateFontW(-S(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_lab = CreateFontW(-S(10), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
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
      L"", WS_POPUP, 0, 0, S(420), S(30), nullptr, nullptr, inst, nullptr);
  if (!g_osd) return;
  g_dpi = (int)GetDpiForWindow(g_osd);
  if (g_dpi <= 0) g_dpi = 96;
  MakeFonts();
  SetLayeredWindowAttributes(g_osd, 0, 235, LWA_ALPHA);
  ShowWindow(g_osd, SW_HIDE);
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
  bool forced;
  int theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    forced = cfg.osd;
    theme = cfg.theme;
  }
  // The overlay belongs to a game: it appears the moment one is detected (or
  // engaged) and goes away when it closes. --osd keeps it up for testing.
  std::string det = eng.detectedGame();
  const bool engaged = eng.engaged();
  if (engaged && !eng.engagedGame().empty()) det = eng.engagedGame();
  if (det.empty() && !forced) {
    if (g_osd) ShowWindow(g_osd, SW_HIDE);
    return;
  }
  EnsureWindow(inst);
  if (!g_osd) return;
  g_engaged = engaged;
  g_game = det;
  uint32_t pid = PidOf(det);
  sensors::SetFrameTimingPid(pid);
  if (!g_timingStarted) g_timingStarted = sensors::StartFrameTiming();
  g_snap = sensors::Read(pid);
  g_theme = theme;
  {
    const double ping = eng.pingMs();
    g_pingMs = ping;
    wchar_t b[24];
    if (ping > 0) swprintf(b, 24, L"%.0f ms", ping);
    else wcscpy(b, L"--");
    g_pingText = b;
  }
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  const int w = BarW(), h = BarH();
  SetWindowRgn(g_osd, CreateRoundRectRgn(0, 0, w + 1, h + 1, S(12), S(12)), TRUE);
  SetWindowPos(g_osd, HWND_TOPMOST, wa.left + S(14), wa.top + S(10), w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  InvalidateRect(g_osd, nullptr, FALSE);
}
