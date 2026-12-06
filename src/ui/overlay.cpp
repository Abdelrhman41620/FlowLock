#include "ui/overlay.h"
#include <windowsx.h>
#include <cstdio>
#include <string>
#include "ui/i18n.h"
#include "ui/theme.h"
#include "util.h"

namespace {
HWND g_w = nullptr;
Backend* g_eng = nullptr;
Config* g_cfg = nullptr;
HINSTANCE g_inst = nullptr;
HFONT g_font1 = nullptr, g_font2 = nullptr;
int g_lang = 0;
std::string g_game;
bool g_engaged = false;
DWORD g_engagedAt = 0;
int g_theme = 0;

const int kW = 420, kH = 78;

COLORREF C(const ImVec4& v) {
  return RGB((int)(v.x * 255), (int)(v.y * 255), (int)(v.z * 255));
}

int Luma(const ImVec4& c) { return (int)(255 * (0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z)); }

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONUP: {
      int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
      if (!g_eng || !g_cfg) return 0;
      if (g_engaged) {
        RECT r;
        GetClientRect(h, &r);
        RECT exit = {r.right - 96, 0, r.right, r.bottom};
        if (x >= exit.left) g_eng->disengage();
      } else {
        g_eng->engage(g_game);
        g_engagedAt = GetTickCount();
      }
      InvalidateRect(h, nullptr, FALSE);
      return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      RECT r;
      GetClientRect(h, &r);
      const Theme& t = GetTheme(g_theme);
      ImVec4 bgv = g_engaged ? Mix(t.accent, t.good, 0.35f) : t.accent;
      COLORREF bg = C(bgv), fg = Luma(bgv) > 140 ? RGB(20, 22, 24) : RGB(245, 246, 243);
      HBRUSH b = CreateSolidBrush(bg);
      FillRect(dc, &r, b);
      DeleteObject(b);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, fg);

      // icon: small padlock drawn with GDI so the pill reads as FlowLock
      int ix = 22, iy = kH / 2 - 15, iw = 26, ih = 22;
      HBRUSH ib = CreateSolidBrush(fg);
      HGDIOBJ oldb = SelectObject(dc, ib);
      HPEN ip = CreatePen(PS_SOLID, 4, fg);
      HGDIOBJ oldp = SelectObject(dc, ip);
      SelectObject(dc, GetStockObject(NULL_BRUSH));
      Arc(dc, ix + 4, iy - 10, ix + iw - 4, iy + 10, ix + iw - 4, iy, ix + 4, iy);
      SelectObject(dc, ib);
      RoundRect(dc, ix, iy, ix + iw, iy + ih, 7, 7);
      SelectObject(dc, oldb);
      SelectObject(dc, oldp);
      DeleteObject(ib);
      DeleteObject(ip);

      RECT text = {ix + iw + 16, 10, r.right - (g_engaged ? 104 : 16), r.bottom - 8};
      HGDIOBJ o1 = SelectObject(dc, g_font1);
      std::wstring l1;
      if (g_engaged)
        l1 = Widen(Tr("gm_on", g_lang));
      else
        l1 = Widen(std::string(Tr("game_detected", g_lang)));
      RECT t1 = text;
      t1.bottom = text.top + 30;
      DrawTextW(dc, l1.c_str(), -1, &t1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
      SelectObject(dc, g_font2);
      std::wstring l2 = Widen(g_game);
      if (g_engaged) l2 = Widen(std::string(Tr("gm_only", g_lang)) + " " + g_game);
      RECT t2 = text;
      t2.top = t1.bottom - 4;
      DrawTextW(dc, l2.c_str(), -1, &t2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
      if (g_engaged) {
        RECT ex = {r.right - 96, 0, r.right, r.bottom};
        HBRUSH eb = CreateSolidBrush(RGB(0, 0, 0));
        (void)eb;
        DeleteObject(eb);
        HPEN ep = CreatePen(PS_SOLID, 1, fg);
        HGDIOBJ op = SelectObject(dc, ep);
        MoveToEx(dc, ex.left, 18, nullptr);
        LineTo(dc, ex.left, r.bottom - 18);
        SelectObject(dc, op);
        DeleteObject(ep);
        SelectObject(dc, g_font2);
        RECT xt = {ex.left, 0, ex.right, r.bottom};
        std::wstring xs = Widen(Tr("exit_gm", g_lang));
        DrawTextW(dc, xs.c_str(), -1, &xt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
      }
      SelectObject(dc, o1);
      EndPaint(h, &ps);
      return 0;
    }
  }
  return DefWindowProcW(h, m, w, l);
}

void EnsureFonts(int lang) {
  if (g_font1 && g_lang == lang) return;
  if (g_font1) { DeleteObject(g_font1); g_font1 = nullptr; }
  if (g_font2) { DeleteObject(g_font2); g_font2 = nullptr; }
  const wchar_t* face = lang == 1 ? L"Tahoma" : L"Segoe UI";
  g_font1 = CreateFontW(-21, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_font2 = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_lang = lang;
}

void Hide() {
  if (g_w) ShowWindow(g_w, SW_HIDE);
}

void Show(HINSTANCE inst) {
  if (!g_w) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_HAND);
    wc.lpszClassName = L"FlowLockGameButton";
    RegisterClassExW(&wc);
    g_w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                          L"FlowLockGameButton", L"FlowLock", WS_POPUP, 0, 0, kW, kH, nullptr, nullptr, inst,
                          nullptr);
    if (!g_w) return;
    SetLayeredWindowAttributes(g_w, 0, 242, LWA_ALPHA);
    SetWindowRgn(g_w, CreateRoundRectRgn(0, 0, kW + 1, kH + 1, kH, kH), TRUE);
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = wa.left + ((wa.right - wa.left) - kW) / 2;
    SetWindowPos(g_w, HWND_TOPMOST, x, wa.top + 18, kW, kH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  }
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  SetWindowPos(g_w, HWND_TOPMOST, wa.left + ((wa.right - wa.left) - kW) / 2, wa.top + 18, kW, kH,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
}  // namespace

bool OverlayVisible() { return g_w && IsWindowVisible(g_w); }

RECT OverlayRect() {
  RECT r{};
  if (g_w) GetWindowRect(g_w, &r);
  return r;
}

void OverlayShutdown() {
  if (g_w) { DestroyWindow(g_w); g_w = nullptr; }
  if (g_font1) { DeleteObject(g_font1); g_font1 = nullptr; }
  if (g_font2) { DeleteObject(g_font2); g_font2 = nullptr; }
}

void OverlayTick(HINSTANCE inst, Config& cfg, Backend& eng) {
  g_inst = inst;
  g_eng = &eng;
  g_cfg = &cfg;
  int lang, theme = 0;
  bool wantOverlay, feature;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    wantOverlay = cfg.overlay;
    feature = cfg.gameMode;
  }
  (void)theme;
  std::string det = eng.detectedGame();
  bool engaged = eng.engaged();
  bool show = wantOverlay && feature && (!det.empty() || engaged);
  if (engaged && eng.engagedGame().size()) det = eng.engagedGame();
  if (!show) {
    Hide();
    g_engaged = engaged;
    return;
  }
  // the engaged pill steps out of the way after a few seconds; the hotkey still exits
  if (engaged && g_engagedAt && GetTickCount() - g_engagedAt > 9000) {
    Hide();
    g_engaged = engaged;
    return;
  }
  EnsureFonts(lang);
  g_game = det;
  if (engaged && !g_engaged) g_engagedAt = GetTickCount();
  g_engaged = engaged;
  g_theme = theme;
  if (!engaged) g_engagedAt = 0;
  bool was = g_w != nullptr;
  (void)was;
  Show(inst);
  InvalidateRect(g_w, nullptr, FALSE);
}
