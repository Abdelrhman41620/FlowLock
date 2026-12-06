#include "ui/osd.h"
#include <windows.h>
#include <algorithm>
using std::min;
using std::max;
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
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
// is the design intent. Compatibility with any anti-cheat is unverified until tested on a real session.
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
int BarW() { return S(440); }
int BarH() { return S(34); }

ULONG_PTR g_gdipTok = 0;

using namespace Gdiplus;

// Text with no panel behind it: a soft dark halo drawn first, then the figure.
// The halo is what keeps white digits readable on a bright map and on a dark one.
float Txt(Graphics& g, const FontFamily& ff, float px, int style, const std::wstring& t, float x, float y,
          Color col) {
  Font f(&ff, px, style, UnitPixel);
  StringFormat sf(StringFormat::GenericTypographic());
  sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
  RectF box;
  g.MeasureString(t.c_str(), -1, &f, PointF(0, 0), &sf, &box);
  const float h = box.Height;
  y = y - h / 2;
  const float d = (float)S(1);
  SolidBrush halo(Color(120, 0, 0, 0));
  const float off[8][2] = {{-d, 0}, {d, 0}, {0, -d}, {0, d}, {-d, -d}, {d, d}, {-d, d}, {d, -d}};
  for (auto& o : off) g.DrawString(t.c_str(), -1, &f, PointF(x + o[0], y + o[1]), &sf, &halo);
  SolidBrush shadow(Color(150, 0, 0, 0));
  g.DrawString(t.c_str(), -1, &f, PointF(x + d, y + d * 1.5f), &sf, &shadow);
  SolidBrush br(col);
  g.DrawString(t.c_str(), -1, &f, PointF(x, y), &sf, &br);
  return x + box.Width;
}

// The overlay is a fully transparent layered window: only digits are drawn, with
// per-pixel alpha. The Valorant minimap sits in the top-left, so the readout is
// one thin line. Nothing is injected into the game; it is a separate window.
void Render() {
  const int w = BarW(), h = BarH();
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  HDC scr = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(scr);
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp || !bits) { DeleteDC(mem); ReleaseDC(nullptr, scr); return; }
  memset(bits, 0, (size_t)w * h * 4);
  HGDIOBJ old = SelectObject(mem, bmp);
  {
    Bitmap bm(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
    Graphics g(&bm);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    FontFamily ff(L"Consolas");
    const Color teal(255, 0x2D, 0xD4, 0xBF), capc(255, 0xB4, 0xC0, 0xD0), valc(255, 0xF1, 0xF5, 0xF9);
    float x = (float)S(4);
    const float cy = h / 2.0f;
    {
      SolidBrush dot(g_engaged ? teal : Color(255, 0x94, 0xA3, 0xB8));
      g.FillEllipse(&dot, x, cy - S(3), (float)S(6), (float)S(6));
      x += S(12);
      x = Txt(g, ff, (float)S(11), FontStyleBold, g_engaged ? L"GAME" : L"LIVE", x, cy,
              g_engaged ? teal : capc) + S(14);
    }
    std::wstring f = g_snap.fps >= 0 ? Num(g_snap.fps, L"") : L"--";
    x = Txt(g, ff, (float)S(20), FontStyleBold, f, x, cy, Color(255, 255, 255, 255)) + S(4);
    x = Txt(g, ff, (float)S(11), FontStyleBold, L"FPS", x, cy + S(2), capc) + S(16);
    Color pc = teal;
    if (g_pingMs > 100) pc = Color(255, 0xF4, 0x3F, 0x5E);
    else if (g_pingMs > 65) pc = Color(255, 0xF5, 0x9E, 0x0B);
    struct It { const wchar_t* cap; std::wstring v; Color c; };
    std::vector<It> its = {{L"PING", g_pingText, g_pingMs > 0 ? pc : valc},
                           {L"CPU", Num(g_snap.cpuPct, L"%"), valc},
                           {L"RAM", Num(g_snap.ramPct, L"%"), valc}};
    if (HasTemp()) its.push_back({L"TEMP", Num(g_snap.cpuTempC, L"\u00B0C"), valc});
    for (auto& it : its) {
      x = Txt(g, ff, (float)S(11), FontStyleBold, it.cap, x, cy + S(1), capc) + S(5);
      x = Txt(g, ff, (float)S(15), FontStyleBold, it.v, x, cy, it.c) + S(16);
    }
  }
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  POINT dst{wa.left + S(14), wa.top + S(8)};
  POINT src{0, 0};
  SIZE sz{w, h};
  BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  UpdateLayeredWindow(g_osd, scr, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(nullptr, scr);
}

LRESULT CALLBACK OsdProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, nullptr); return 0;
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
      L"", WS_POPUP, 0, 0, S(440), S(34), nullptr, nullptr, inst, nullptr);
  if (!g_osd) return;
  g_dpi = (int)GetDpiForWindow(g_osd);
  if (g_dpi <= 0) g_dpi = 96;
  MakeFonts();
  if (!g_gdipTok) { GdiplusStartupInput in; GdiplusStartup(&g_gdipTok, &in, nullptr); }
  ShowWindow(g_osd, SW_SHOWNOACTIVATE);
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
  bool forced, inGame;
  int theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    forced = cfg.osd;
    inGame = cfg.osdInGame;
    theme = cfg.theme;
  }
  // The overlay belongs to a game: it appears the moment one is detected (or
  // engaged) and goes away when it closes. --osd keeps it up for testing.
  std::string det = eng.detectedGame();
  const bool engaged = eng.engaged();
  if (engaged && !eng.engagedGame().empty()) det = eng.engagedGame();
  if ((det.empty() || !inGame) && !forced) {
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
  ShowWindow(g_osd, SW_SHOWNOACTIVATE);
  Render();
}
