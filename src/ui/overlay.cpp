#include "ui/overlay.h"
#include <windowsx.h>
#include <cstdio>
#include <string>
#include "ui/i18n.h"
#include "ui/theme.h"
#include "util.h"

// The Game mode badge. One small pane of glass at the top of the screen: the
// FlowLock mark, what it is doing, and the game it is doing it for. It is a
// layered, never-activating, always-on-top window with no injection into the
// game and no hooks, and no hooks. Behaviour under anti-cheat is untested on a real session.
namespace {
HWND g_w = nullptr;
Backend* g_eng = nullptr;
Config* g_cfg = nullptr;
HINSTANCE g_inst = nullptr;
HFONT g_f1 = nullptr, g_f2 = nullptr;
int g_lang = -1;
int g_dpi = 96;
std::string g_game;
bool g_engaged = false;
DWORD g_engagedAt = 0;
int g_theme = 0;

const int kW = 460, kH = 52;

int S(int v) { return (int)((double)v * g_dpi / 96.0 + 0.5); }

COLORREF C(const ImVec4& v) {
  return RGB((int)(v.x * 255 + 0.5f), (int)(v.y * 255 + 0.5f), (int)(v.z * 255 + 0.5f));
}
COLORREF Edge(const ImVec4& v, double a) {
  return RGB((int)(v.x * 255 * a), (int)(v.y * 255 * a), (int)(v.z * 255 * a));
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONUP: {
      int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
      (void)y;
      if (!g_eng || !g_cfg) return 0;
      RECT r;
      GetClientRect(h, &r);
      if (g_engaged) {
        RECT ex = {r.right - S(72), 0, r.right, r.bottom};
        if (x >= ex.left) g_eng->disengage();
      } else if (x < r.right - S(72)) {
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

      HBRUSH b = CreateSolidBrush(C(t.card));
      FillRect(dc, &r, b);
      DeleteObject(b);
      SetBkMode(dc, TRANSPARENT);

      // A hairline along the top edge, the same "lit from above" cue the cards
      // in the app use, and a bottom edge so the pill has a shape on any game.
      HPEN top = CreatePen(PS_SOLID, 1, Edge(Mix(t.card, ImVec4(1, 1, 1, 1), 0.45f), 1.0));
      HGDIOBJ op = SelectObject(dc, top);
      MoveToEx(dc, S(16), 1, nullptr);
      LineTo(dc, r.right - S(16), 1);
      SelectObject(dc, op);
      DeleteObject(top);
      HPEN bot = CreatePen(PS_SOLID, 1, Edge(t.dim, 0.55));
      op = SelectObject(dc, bot);
      MoveToEx(dc, 0, r.bottom - 1, nullptr);
      LineTo(dc, r.right, r.bottom - 1);
      SelectObject(dc, op);
      DeleteObject(bot);

      // Mark: a small rounded square in the accent with the FlowLock bolt cut
      // out of it. Two convex quads, because a bolt is concave.
      const int ms = S(26), mx = S(14), my = (r.bottom - S(26)) / 2;
      ImVec4 acc = g_engaged ? Mix(t.accent, t.good, 0.45f) : t.accent;
      HBRUSH mb = CreateSolidBrush(C(acc));
      HGDIOBJ ob = SelectObject(dc, mb);
      HPEN np = (HPEN)GetStockObject(NULL_PEN);
      HGDIOBJ opn = SelectObject(dc, np);
      RoundRect(dc, mx, my, mx + ms, my + ms, S(8), S(8));
      SelectObject(dc, opn);
      SelectObject(dc, ob);
      DeleteObject(mb);
      {
        const int cxm = mx + ms / 2, cym = my + ms / 2;
        const int u = ms / 2;
        POINT q1[4] = {{cxm + u * 5 / 20, cym - u * 11 / 20}, {cxm - u * 6 / 20, cym + u * 2 / 20},
                       {cxm, cym + u * 2 / 20}, {cxm + u * 2 / 20, cym - u * 4 / 20}};
        POINT q2[4] = {{cxm, cym + u * 2 / 20}, {cxm - u * 3 / 20, cym + u * 11 / 20},
                       {cxm + u * 6 / 20, cym - u * 2 / 20}, {cxm + u * 1 / 20, cym - u * 2 / 20}};
        HBRUSH ink = CreateSolidBrush(C(t.card));
        HGDIOBJ oi = SelectObject(dc, ink);
        Polygon(dc, q1, 4);
        Polygon(dc, q2, 4);
        SelectObject(dc, oi);
        DeleteObject(ink);
      }

      // Two lines: the state, then the game. Both left-aligned, 4px apart, so
      // the badge reads as one sentence instead of a header and a caption.
      const int tx = mx + ms + S(12);
      const int rightPad = g_engaged ? S(72) : S(22);
      RECT l1{tx, S(8), r.right - rightPad, S(26)};
      SelectObject(dc, g_f1);
      SetTextColor(dc, C(t.text));
      std::wstring a = Widen(std::string(Tr(g_engaged ? "gm_on" : "game_detected", g_lang)));
      DrawTextW(dc, a.c_str(), -1, &l1, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
      RECT l2{tx, S(27), r.right - rightPad, S(43)};
      SelectObject(dc, g_f2);
      SetTextColor(dc, Edge(t.dim, 1.0));
      std::wstring sub = Widen(g_game);
      if (g_engaged) {
        // Say what is really happening: a user-pressed game mode follows the cut/slow
        // setting, an automatic one only ever slows.
        bool cut = g_cfg->strictCut && !g_eng->autoEngaged();
        sub = Widen(std::string(Tr(cut ? "gm_cut" : "gm_slow", g_lang)) + " " + g_game);
      }
      DrawTextW(dc, sub.c_str(), -1, &l2, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

      // Right side: a quiet Exit while engaged, nothing while it is only
      // offering. A thin divider keeps the two zones apart.
      if (g_engaged) {
        HPEN dv = CreatePen(PS_SOLID, 1, Edge(t.dim, 0.45));
        op = SelectObject(dc, dv);
        MoveToEx(dc, r.right - rightPad, S(14), nullptr);
        LineTo(dc, r.right - rightPad, r.bottom - S(14));
        SelectObject(dc, op);
        DeleteObject(dv);
        RECT xt{r.right - rightPad, 0, r.right - S(10), r.bottom};
        SelectObject(dc, g_f2);
        SetTextColor(dc, Edge(t.dim, 1.0));
        std::wstring xs = Widen(std::string(Tr("exit_gm", g_lang)));
        DrawTextW(dc, xs.c_str(), -1, &xt, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
      }

      EndPaint(h, &ps);
      return 0;
    }
  }
  return DefWindowProcW(h, m, w, l);
}

void EnsureFonts(int lang) {
  if (g_f1 && g_lang == lang) return;
  if (g_f1) { DeleteObject(g_f1); g_f1 = nullptr; }
  if (g_f2) { DeleteObject(g_f2); g_f2 = nullptr; }
  const wchar_t* face = lang == 1 ? L"Tahoma" : L"Segoe UI";
  g_f1 = CreateFontW(-S(15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                     CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_f2 = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                     CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
  g_lang = lang;
}

void Hide() {
  if (g_w) ShowWindow(g_w, SW_HIDE);
}

// A hidden button costs a window, two fonts and a region. After half a minute
// with nothing to show they are given back, and the next Show builds them again.
constexpr ULONGLONG kIdleReleaseMs = 30000;
ULONGLONG g_hiddenSince = 0;

void ReleaseAll() {
  if (g_w) { DestroyWindow(g_w); g_w = nullptr; }
  if (g_f1) { DeleteObject(g_f1); g_f1 = nullptr; }
  if (g_f2) { DeleteObject(g_f2); g_f2 = nullptr; }
  g_lang = -1;
}

// Called on every tick the button stays hidden. It never releases while the
// button is on screen: the caller only gets here after Hide().
void NoteHidden() {
  const ULONGLONG now = GetTickCount64();
  if (!g_hiddenSince) { g_hiddenSince = now; return; }
  if (now - g_hiddenSince >= kIdleReleaseMs) {
    ReleaseAll();
    g_hiddenSince = 0;
  }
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
                          L"FlowLockGameButton", L"FlowLock", WS_POPUP, 0, 0, S(kW), S(kH), nullptr, nullptr,
                          inst, nullptr);
    if (!g_w) return;
    g_dpi = (int)GetDpiForWindow(g_w);
    if (g_dpi <= 0) g_dpi = 96;
    SetLayeredWindowAttributes(g_w, 0, 244, LWA_ALPHA);
    SetWindowRgn(g_w, CreateRoundRectRgn(0, 0, S(kW) + 1, S(kH) + 1, S(kH), S(kH)), TRUE);
  }
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  SetWindowPos(g_w, HWND_TOPMOST, wa.left + ((wa.right - wa.left) - S(kW)) / 2, wa.top + S(18), S(kW), S(kH),
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
}  // namespace

bool OverlayVisible() { return g_w && IsWindowVisible(g_w); }

RECT OverlayRect() {
  RECT r{};
  if (g_w) GetWindowRect(g_w, &r);
  return r;
}

void OverlayShutdown() { ReleaseAll(); }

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
  std::string det = eng.detectedGame();
  bool engaged = eng.engaged();
  bool show = wantOverlay && feature && (!det.empty() || engaged);
  if (engaged && eng.engagedGame().size()) det = eng.engagedGame();
  if (!show) {
    Hide();
    NoteHidden();
    g_engaged = engaged;
    return;
  }
  // the engaged pill steps out of the way after a few seconds; the hotkey still exits
  if (engaged && g_engagedAt && GetTickCount() - g_engagedAt > 9000) {
    Hide();
    NoteHidden();
    g_engaged = engaged;
    return;
  }
  EnsureFonts(lang);
  g_game = det;
  if (engaged && !g_engaged) g_engagedAt = GetTickCount();
  g_engaged = engaged;
  g_theme = theme;
  if (!engaged) g_engagedAt = 0;
  g_hiddenSince = 0;
  Show(inst);
  InvalidateRect(g_w, nullptr, FALSE);
}
