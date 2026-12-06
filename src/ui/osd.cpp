#include "ui/osd.h"
#include <cstdio>
#include <string>
#include "ui/i18n.h"
#include "ui/theme.h"
#include "util.h"

namespace {
HWND g_osd = nullptr;
std::wstring g_text = L"FlowLock";
COLORREF g_bg = RGB(30, 31, 34), g_fg = RGB(216, 217, 211), g_ac = RGB(141, 185, 168);
HFONT g_font = nullptr;

COLORREF C(const ImVec4& v) {
  return RGB((int)(v.x * 255), (int)(v.y * 255), (int)(v.z * 255));
}

LRESULT CALLBACK OsdProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      RECT r;
      GetClientRect(h, &r);
      HBRUSH b = CreateSolidBrush(g_bg);
      FillRect(dc, &r, b);
      DeleteObject(b);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, g_fg);
      HGDIOBJ old = SelectObject(dc, g_font);
      DrawTextW(dc, g_text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
      SelectObject(dc, old);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
  }
  return DefWindowProcW(h, m, w, l);
}

std::wstring Fmt(double bps) {
  wchar_t b[32];
  if (bps < 1024) swprintf(b, 32, L"%.0f B/s", bps);
  else if (bps < 1024 * 1024) swprintf(b, 32, L"%.0f KB/s", bps / 1024);
  else swprintf(b, 32, L"%.1f MB/s", bps / 1024 / 1024);
  return b;
}
}  // namespace

void OsdShutdown() {
  if (g_osd) { DestroyWindow(g_osd); g_osd = nullptr; }
  if (g_font) { DeleteObject(g_font); g_font = nullptr; }
}

void OsdTick(HINSTANCE inst, Config& cfg, Backend& eng) {
  bool on;
  int theme;
  int lang;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    on = cfg.osd;
    theme = cfg.theme;
    lang = cfg.lang;
  }
  if (!on) { OsdShutdown(); return; }
  const int W = 330, H = 38;
  if (!g_osd) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OsdProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"FlowLockOsd";
    RegisterClassExW(&wc);
    g_osd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            L"FlowLockOsd", L"", WS_POPUP, 0, 0, W, H, nullptr, nullptr, inst, nullptr);
    if (!g_osd) return;
    SetLayeredWindowAttributes(g_osd, 0, 225, LWA_ALPHA);
    SetWindowRgn(g_osd, CreateRoundRectRgn(0, 0, W + 1, H + 1, H, H), TRUE);
    g_font = CreateFontW(-17, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    SetWindowPos(g_osd, HWND_TOPMOST, wa.right - W - 16, wa.bottom - H - 16, W, H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  }
  const Theme& t = GetTheme(theme);
  g_bg = C(t.card);
  g_fg = C(t.text);
  wchar_t buf[160];
  double ping = eng.pingMs();
  std::wstring down = Widen(Tr("down", lang)), up = Widen(Tr("up", lang));
  if (ping > 0)
    swprintf(buf, 160, L"%ls %ls   %ls %ls   %.0f ms", down.c_str(), Fmt(eng.totalDownBps()).c_str(),
             up.c_str(), Fmt(eng.totalUpBps()).c_str(), ping);
  else
    swprintf(buf, 160, L"%ls %ls   %ls %ls", down.c_str(), Fmt(eng.totalDownBps()).c_str(), up.c_str(),
             Fmt(eng.totalUpBps()).c_str());
  g_text = buf;
  InvalidateRect(g_osd, nullptr, FALSE);
}
