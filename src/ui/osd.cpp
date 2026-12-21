#include "ui/osd.h"
#include <winsock2.h>
#include <windows.h>
#include <algorithm>
#include <cwchar>
#include <cwctype>
using std::min;
using std::max;
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#include <tlhelp32.h>
#include <iphlpapi.h>
#include <cstdio>
#include <string>
#include "core/sensors.h"
#include "core/linenet.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "util.h"

// The in-game overlay. It draws itself with GDI into a layered, click-through,
// never-activating window that sits above the game - the same shape of window
// the Windows volume bar uses. Nothing is injected into the game, nothing hooks
// its Present, and no kernel driver is loaded to read a sensor, which is what
// is the design intent. Behaviour under any anti-cheat is untested on a real session.
namespace {
HWND g_osd = nullptr;
HFONT g_hero = nullptr, g_val = nullptr, g_lab = nullptr, g_name = nullptr;
int g_dpi = 96;
int g_theme = 0;
double g_netDown = 0;
int g_osdTheme = 0;
std::wstring g_pingText = L"--";
std::string g_matchState = "none";
double g_matchRtt = -1;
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

ULONG_PTR g_gdipTok = 0;

using namespace Gdiplus;

struct Reading {
  const wchar_t* cap;
  std::wstring val;
  const wchar_t* unit;
  Color col;
};

const FontFamily& Family() {
  static FontFamily* f = nullptr;
  if (!f) {
    const wchar_t* names[] = {L"Cascadia Mono", L"JetBrains Mono", L"Consolas"};
    for (const wchar_t* n : names) {
      FontFamily* c = new FontFamily(n);
      if (c->IsAvailable()) { f = c; break; }
      delete c;
    }
    if (!f) f = new FontFamily(L"Courier New");
  }
  return *f;
}

float Measure(Graphics& g, float px, int style, const std::wstring& t) {
  Font f(&Family(), px, style, UnitPixel);
  StringFormat sf(StringFormat::GenericTypographic());
  sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
  RectF box;
  g.MeasureString(t.c_str(), -1, &f, PointF(0, 0), &sf, &box);
  return box.Width;
}

// Text with no panel behind it: a hard dark halo and a short drop shadow, drawn
// first, then the figure. That is what keeps the digits readable on a white sky
// and on a dark corridor. y is the vertical centre of the line.
float Txt(Graphics& g, float px, int style, const std::wstring& t, float x, float y, Color col) {
  Font f(&Family(), px, style, UnitPixel);
  StringFormat sf(StringFormat::GenericTypographic());
  sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
  RectF box;
  g.MeasureString(t.c_str(), -1, &f, PointF(0, 0), &sf, &box);
  y -= box.Height / 2;
  const float d = (float)S(1);
  SolidBrush halo(Color(190, 0, 0, 0));
  const float off[8][2] = {{-d, 0}, {d, 0}, {0, -d}, {0, d}, {-d, -d}, {d, d}, {-d, d}, {d, -d}};
  for (auto& o : off) g.DrawString(t.c_str(), -1, &f, PointF(x + o[0], y + o[1]), &sf, &halo);
  SolidBrush shadow(Color(200, 0, 0, 0));
  g.DrawString(t.c_str(), -1, &f, PointF(x + d, y + d * 1.5f), &sf, &shadow);
  SolidBrush br(col);
  g.DrawString(t.c_str(), -1, &f, PointF(x, y), &sf, &br);
  return x + box.Width;
}

std::wstring Rate(double bps, std::wstring& unit) {
  wchar_t b[24];
  const double kb = bps / 1024.0;
  if (kb < 1000) { swprintf(b, 24, L"%.0f", kb < 0 ? 0 : kb); unit = L"KB/s"; }
  else { swprintf(b, 24, L"%.1f", kb / 1024.0); unit = L"MB/s"; }
  return b;
}

// Colour themes: one soft tone per readout. Ping and temperature still shift to
// amber and red when they are bad, whatever the theme.
const unsigned kPal[4][6] = {
    // FPS, TEMP, RAM, PING, NET
    {0xF8FAFC, 0xFBBF77, 0xB9A7F5, 0x5EEAD4, 0x7DD3FC, 0xFDA4AF},  // Soft: pastel, one tone each
    {0xF1F5F9, 0xE2E8F0, 0xE2E8F0, 0x5EEAD4, 0xE2E8F0, 0xE2E8F0},  // Mono: white, only ping coloured
    {0x39FF88, 0xFFB020, 0xC77DFF, 0x00E5FF, 0x4D9DFF, 0xFF5CA8},  // Neon
    {0xFFF1D6, 0xFFB86B, 0xFFA3A3, 0xB8E986, 0xF7D774, 0xFF9E7A}}; // Warm
Color Pal(int i) {
  const unsigned v = kPal[g_osdTheme & 3][i];
  return Color(255, (v >> 16) & 255, (v >> 8) & 255, v & 255);
}

std::vector<Reading> Readings(int mask) {
  const Color capCol(255, 0xCB, 0xD5, 0xE1);
  std::vector<Reading> r;
  if (mask & 1) r.push_back({L"FPS", g_snap.fps > 0.5 ? Num(g_snap.fps, L"") : L"--", L"", Pal(0)});
  if ((mask & 2) && g_snap.cpuTempC > 0) {
    Color c = Pal(1);
    if (g_snap.cpuTempC > 88) c = Color(255, 0xF4, 0x3F, 0x5E);
    else if (g_snap.cpuTempC > 78) c = Color(255, 0xF5, 0x9E, 0x0B);
    r.push_back({L"TEMP", Num(g_snap.cpuTempC, L""), L"\u00B0C", c});
  }
  if (mask & 4) r.push_back({L"RAM", g_snap.ramUsedMb >= 0 ? Num(g_snap.ramUsedMb / 1024.0, L"", 1) : L"--", L"GB", Pal(2)});
  if (mask & 8) {
    Color c = Pal(3);
    auto shade = [&](double ms) {
      if (ms > 100) c = Color(255, 0xF4, 0x3F, 0x5E);
      else if (ms > 65) c = Color(255, 0xF5, 0x9E, 0x0B);
    };
    // Two different numbers, never one wearing the other's name. The scoreboard's
    // figure is measured inside the game and cannot be read from outside; what is
    // measured here is the wire to the server the game is playing on, and it says
    // so. When that server stays silent the strip shows the dash and puts the
    // line figure beside it, rather than a number that would be taken for it.
    const bool inMatch = g_matchState != "none" && g_matchState != "";
    if (inMatch && g_matchState == "match" && g_matchRtt > 0) {
      shade(g_matchRtt);
      r.push_back({L"MATCH", Num(g_matchRtt, L""), L"ms", c});
    } else if (inMatch) {
      r.push_back({L"MATCH", L"--", L"", c});
      if (g_pingMs > 0) r.push_back({L"LINE", Num(g_pingMs, L""), L"ms", Pal(3)});
    } else {
      shade(g_pingMs);
      r.push_back({L"LINE", g_pingMs > 0 ? Num(g_pingMs, L"") : L"--", L"ms", c});
    }
  }
  if (mask & 16) {
    if (g_netDown < 0) {
      // No reading at all is a dash, never a zero that reads as an idle line.
      r.push_back({L"NET", L"--", L"", Pal(4)});
    } else {
      std::wstring u;
      std::wstring v = Rate(g_netDown, u);
      r.push_back({L"NET", v, nullptr, Pal(4)});
      r.back().unit = (u == L"MB/s") ? L"MB/s" : L"KB/s";
    }
  }
  if ((mask & 64) && g_snap.gpuPct >= 0) r.push_back({L"GPU", Num(g_snap.gpuPct, L""), L"%", Pal(5)});
  if (mask & 32) r.push_back({L"CPU", Num(g_snap.cpuPct, L""), L"%", Color(255, 0xFD, 0xA4, 0xAF)});
  (void)capCol;
  return r;
}

// The overlay is a fully transparent layered window: only digits are drawn, with
// per-pixel alpha, so there is no card, no background and nothing to cover. Three
// layouts (row, stack, grid) pin tight to a chosen corner. It is a separate
// window; nothing is injected into the game.
void Render(int layout, int corner, int mask) {
  Bitmap scratch(1, 1, PixelFormat32bppPARGB);
  Graphics mg(&scratch);
  mg.SetTextRenderingHint(TextRenderingHintAntiAlias);
  const float numPx = (float)S(14), capPx = (float)S(14), unitPx = (float)S(14);
  const float gapCap = (float)S(7), gapRow = (float)S(18);
  std::vector<Reading> rs = Readings(mask);
  if (rs.empty()) return;
  const int n = (int)rs.size();
  const float minVal = Measure(mg, numPx, FontStyleBold, L"8888");
  std::vector<float> cw(n), vw(n), uw(n);
  for (int i = 0; i < n; i++) {
    cw[i] = Measure(mg, capPx, FontStyleBold, rs[i].cap);
    vw[i] = Measure(mg, numPx, FontStyleBold, rs[i].val);
    uw[i] = rs[i].unit && *rs[i].unit ? Measure(mg, unitPx, FontStyleBold, rs[i].unit) + S(2) : 0.f;
  }
  const float lineH = (float)S(20);
  // Pixel positions of every item, relative to the content's top-left.
  struct P { float x, y, numRight; };  // numRight < 0: number follows its caption
  std::vector<P> ps(n);
  float cw_total = 0, ch_total = 0;
  const float numMin = minVal * 0.8f;
  if (layout == 1) {  // stack: captions on one left edge, numbers on one right edge, units in one column
    float capRail = 0, numRail = numMin, unitRail = 0;
    for (int i = 0; i < n; i++) { capRail = std::max(capRail, cw[i]); numRail = std::max(numRail, vw[i]); unitRail = std::max(unitRail, uw[i]); }
    const float edge = capRail + S(8) + numRail;
    (void)edge;
    const float vx0 = capRail + S(6);
    for (int i = 0; i < n; i++) ps[i] = {0, i * (lineH + S(4)), -vx0 - 1};
    cw_total = vx0 + numRail + S(2) + unitRail;
    ch_total = n * lineH + (n - 1) * S(4);
  } else if (layout == 2) {  // grid: 2 rows, each column its own caption/number/unit rails
    const int cols = (n + 1) / 2;
    std::vector<float> capW(cols, 0), numW(cols, numMin), unitW(cols, 0), colX(cols);
    for (int i = 0; i < n; i++) {
      const int c = i % cols;
      capW[c] = std::max(capW[c], cw[i]);
      numW[c] = std::max(numW[c], vw[i]);
      unitW[c] = std::max(unitW[c], uw[i]);
    }
    float x = 0;
    for (int c = 0; c < cols; c++) { colX[c] = x; x += capW[c] + S(6) + numW[c] + unitW[c] + S(18); }
    for (int i = 0; i < n; i++) {
      const int c = i % cols;
      ps[i] = {colX[c], (i / cols) * (lineH + S(4)), -(capW[c] + S(6)) - 1};
    }
    cw_total = x - S(18);
    ch_total = (n > cols ? 2 : 1) * lineH + (n > cols ? S(4) : 0);
  } else {  // row
    float x = 0;
    for (int i = 0; i < n; i++) {
      ps[i] = {x, 0, -1};
      x += cw[i] + gapCap + std::max(vw[i], numMin) + uw[i] + gapRow;
    }
    cw_total = x - gapRow;
    ch_total = lineH;
  }
  const int pad = S(4);
  const int w = (int)(cw_total + 2 * pad + 2), h = (int)(ch_total + 2 * pad + 2);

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
    const Color capCol(255, 0xCB, 0xD5, 0xE1);
    for (int i = 0; i < n; i++) {
      const float x0 = pad + 1 + ps[i].x, cy = pad + 1 + ps[i].y + lineH / 2;
      Txt(g, capPx, FontStyleBold, rs[i].cap, x0, cy, Color(255, 0xA8, 0xB4, 0xC6));
      float vx;
      if (ps[i].numRight < -1) vx = x0 + (-ps[i].numRight - 1);  // numbers start on one left edge after the labels
      else vx = x0 + cw[i] + gapCap;
      const float ex = Txt(g, numPx, FontStyleBold, rs[i].val, vx, cy, rs[i].col);
      if (rs[i].unit && *rs[i].unit) Txt(g, unitPx, FontStyleBold, rs[i].unit, ex + S(2), cy, Color(255, 0xA8, 0xB4, 0xC6));
    }
  }
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  {
    // The monitor the game is on, not always the primary one.
    HMONITOR mon = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
  }
  const int inX = S(10), inY = S(6);
  POINT dst{(corner == 1 || corner == 3) ? wa.right - inX - w : wa.left + inX,
            (corner == 2 || corner == 3) ? wa.bottom - inY - h : wa.top + inY};
  POINT src{0, 0};
  SIZE sz{w, h};
  BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  SetWindowPos(g_osd, HWND_TOPMOST, dst.x, dst.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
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

// ---- Is a game the window in front? -------------------------------------
// The strip must not depend on traffic to know a game is running. An offline
// game sends nothing, so a detector fed by packets says "no game" a few seconds
// in and the strip disappears, then flickers back whenever the game's own
// telemetry or a save sync wakes the network. That is the five seconds on, then
// gone for twenty minutes, that he reported outside Valorant.
//
// The window is the evidence that does not blink: a process that owns a window
// covering its monitor, and is not one of the desktop's own applications, is a
// game in front of him.
bool DesktopAppExe(const std::wstring& exe) {
  static const wchar_t* kNotGames[] = {
      L"explorer.exe", L"dwm.exe", L"searchhost.exe", L"startmenuexperiencehost.exe",
      L"shellexperiencehost.exe", L"textinputhost.exe", L"applicationframehost.exe",
      L"lockapp.exe", L"flowlock.exe", L"chrome.exe", L"msedge.exe", L"firefox.exe",
      L"opera.exe", L"brave.exe", L"vivaldi.exe", L"devenv.exe", L"code.exe",
      L"notepad.exe", L"mspaint.exe", L"wordpad.exe", L"winword.exe", L"excel.exe",
      L"powerpnt.exe", L"acrobat.exe", L"acrord32.exe", L"vlc.exe", L"mpv.exe",
      L"potplayermini64.exe", L"wmplayer.exe", L"teams.exe", L"zoom.exe",
      L"discord.exe", L"spotify.exe", L"steam.exe", L"steamwebhelper.exe",
      L"taskmgr.exe", L"mmc.exe", L"regedit.exe", L"cmd.exe", L"powershell.exe",
      L"windowsterminal.exe", L"settingsexperiencehost.exe", L"systemsettings.exe",
      // Full-screen viewers and editors: they cover the screen without being a
      // game, and the strip has no business appearing over them.
      L"photos.exe", L"microsoft.photos.exe", L"mpc-hc64.exe", L"mpc-be64.exe",
      L"photoshop.exe", L"magnify.exe", L"snippingtool.exe", L"screensketch.exe",
      L"video.ui.exe", L"zunemusic.exe", L"zunevideo.exe"};
  for (const wchar_t* n : kNotGames)
    if (exe == n) return true;
  return false;
}

std::wstring ForegroundExe(DWORD* pidOut) {
  HWND fg = GetForegroundWindow();
  if (!fg) return std::wstring();
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  if (!pid || pid == GetCurrentProcessId()) return std::wstring();
  // A game owns its screen: the window has to cover most of its monitor, which
  // is what separates a game from a window that happens to be maximised.
  bool covers = false;
  {
    RECT wr{};
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetWindowRect(fg, &wr) && GetMonitorInfoW(mon, &mi)) {
      const double wa = (double)(wr.right - wr.left) * (double)(wr.bottom - wr.top);
      const double ma = (double)(mi.rcMonitor.right - mi.rcMonitor.left) *
                        (double)(mi.rcMonitor.bottom - mi.rcMonitor.top);
      covers = ma > 0 && wa >= 0.9 * ma;
    }
  }
  if (!covers) return std::wstring();
  std::wstring exe;
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (h) {
    wchar_t path[512];
    DWORD n = 512;
    if (QueryFullProcessImageNameW(h, 0, path, &n) && n) {
      const wchar_t* slash = wcsrchr(path, L'\\');
      exe = slash ? slash + 1 : path;
      for (auto& ch : exe) ch = (wchar_t)towlower(ch);
    }
    CloseHandle(h);
  }
  if (exe.empty() || DesktopAppExe(exe)) return std::wstring();
  if (pidOut) *pidOut = pid;
  return exe;
}

// The pid in front and how long it has been there. A game that briefly loses the
// foreground (an anti-cheat prompt, a splash) must not blink the strip away.
DWORD g_fgPid = 0;
std::wstring g_fgExe;
ULONGLONG g_fgSince = 0;

bool ForegroundGame(DWORD* pid, std::wstring* exe) {
  DWORD p = 0;
  const std::wstring e = ForegroundExe(&p);
  const ULONGLONG now = GetTickCount64();
  if (e.empty()) {
    // Hold the last game for a moment so a one-tick foreground change does not
    // hide the strip; after that it is genuinely gone.
    if (g_fgPid && now - g_fgSince < 4000) { if (pid) *pid = g_fgPid; if (exe) *exe = g_fgExe; return true; }
    g_fgPid = 0;
    g_fgExe.clear();
    g_fgSince = 0;
    return false;
  }
  if (p != g_fgPid) { g_fgPid = p; g_fgExe = e; g_fgSince = now; }
  if (pid) *pid = g_fgPid;
  if (exe) *exe = g_fgExe;
  return true;
}

// A hidden strip costs a window and four fonts, and it can stay hidden for hours
// while the game is closed. After half a minute with nothing to show they are
// given back; the next time the gate passes, EnsureWindow builds them again. The
// 4 s foreground hysteresis above is untouched, so a game that briefly loses the
// foreground does not start this timer.
constexpr ULONGLONG kOsdIdleReleaseMs = 30000;
ULONGLONG g_hiddenSince = 0;

void ReleaseStrip() {
  if (!g_osd) return;
  DestroyWindow(g_osd);
  g_osd = nullptr;
  HFONT* fs[4] = {&g_hero, &g_val, &g_lab, &g_name};
  for (HFONT* f : fs) {
    if (*f) { DeleteObject(*f); *f = nullptr; }
  }
}

// Called on every tick the gate refuses. Never releases while the strip is up for
// testing (--osd), because that is a person looking at it.
void NoteHidden(bool forced) {
  if (forced) { g_hiddenSince = 0; return; }
  const ULONGLONG now = GetTickCount64();
  if (!g_hiddenSince) { g_hiddenSince = now; return; }
  if (now - g_hiddenSince >= kOsdIdleReleaseMs) {
    ReleaseStrip();
    g_hiddenSince = 0;
  }
}

bool OsdGateShow(const std::string& det, bool inGame, bool inFront, bool forced, bool fgGame) {
  if (forced) return true;
  if (!inGame) return false;
  // A game we know by name shows while it is in front; a game we only know by
  // its window shows for as long as that window is the one on screen.
  return fgGame || (!det.empty() && inFront);
}

void OsdShutdown() {
  ReleaseStrip();
  g_timingStarted = false;
}

void OsdTick(HINSTANCE inst, Config& cfg, Backend& eng) {
  bool forced, inGame;
  int layout, corner, mask, othm, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    forced = cfg.osd;
    inGame = cfg.osdInGame;
    layout = cfg.osdLayout;
    corner = cfg.osdCorner;
    mask = cfg.osdMask;
    othm = cfg.osdTheme;
    theme = cfg.theme;
  }
  // The overlay belongs to a game: it appears the moment one is detected (or
  // engaged) and goes away when it closes. --osd keeps it up for testing.
  std::string det = eng.detectedGame();
  const bool engaged = eng.engaged();
  if (engaged && !eng.engagedGame().empty()) det = eng.engagedGame();
  // The strip belongs to the game on screen, not to a game that is merely
  // running: it hides the moment the window in front belongs to something else
  // and comes back when the game is in front again. The window is the test
  // because a game keeps its process alive behind the desktop and behind other
  // apps, which is why the overlay used to sit on the desktop.
  bool inFront = eng.detectedForeground();
  const uint32_t gpid = eng.osdGamePid();
  if (gpid) {
    DWORD fpid = 0;
    HWND fg = GetForegroundWindow();
    if (fg) GetWindowThreadProcessId(fg, &fpid);
    if (fpid == gpid) inFront = true;
  }
  DWORD fgPid = 0;
  std::wstring fgExe;
  const bool fgGame = ForegroundGame(&fgPid, &fgExe);
  if (det.empty() && fgGame && !fgExe.empty()) {
    // The engine knows no name for this one; the window does. Show the program
    // name rather than nothing, so the strip reads as belonging to something.
    std::wstring n = fgExe;
    const size_t dot = n.rfind(L'.');
    if (dot != std::wstring::npos && dot > 0) n = n.substr(0, dot);
    std::string a(n.begin(), n.end());
    det = a;
  }
  if (!OsdGateShow(det, inGame, inFront, forced, fgGame)) {
    if (g_osd) ShowWindow(g_osd, SW_HIDE);
    NoteHidden(forced);
    // The engine owns the frame-event session and stops it when no game is on
    // screen, so there is nothing to stop from here.
    return;
  }
  g_hiddenSince = 0;
  EnsureWindow(inst);
  if (!g_osd) return;
  // Hiding the strip is what a gate failure does, so a gate that passes again has
  // to bring it back. Before this the window was only shown when it was created,
  // which meant one hide was permanent until the window was destroyed.
  if (!IsWindowVisible(g_osd)) ShowWindow(g_osd, SW_SHOWNOACTIVATE);
  g_engaged = engaged;
  g_game = det;
  // The numbers come from the engine, which lives in the service: the overlay
  // keeps working with this window unloaded in the tray.
  g_snap.fps = eng.osdFps();
  g_snap.cpuPct = eng.osdCpuPct();
  g_snap.ramUsedMb = eng.osdRamUsedMb();
  g_snap.gpuPct = eng.osdGpuPct();
  g_snap.cpuTempC = eng.osdCpuTempC();
  g_theme = theme;
  {
    g_matchState = eng.matchState();
    g_matchRtt = eng.matchRtt();
    const double ping = eng.pingMs();
    g_pingMs = ping;
    wchar_t b[24];
    if (ping > 0) swprintf(b, 24, L"%.0f ms", ping);
    else wcscpy(b, L"--");
    g_pingText = b;
  }
  g_osdTheme = othm;
  // Adapter counters, not the engine's per-app sums: live in light mode too, and
  // it cannot read zero while the line is busy.
  g_netDown = linenet::DownBps();
  Render(layout, corner, mask);
}
