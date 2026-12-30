#include "ui/app_ui.h"
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winreg.h>
#include <algorithm>
#include <ctime>
#include <vector>
#include <filesystem>
#include <string>
#include <cfloat>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <atomic>
#include <mutex>
#include <thread>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "ui/appicons.h"
#include "ui/arabic.h"
#include "core/saver.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/voicefix.h"
#include "core/vpn.h"
#include "ui/flags.h"
#include "core/vpn.h"
#include "core/relays.h"
#include "core/update.h"
#include "core/vpngate.h"
#include "util.h"
int g_gameScrollDemo = 0;  // screenshot aid: --gamescroll=1 shows the lower half of the Game Mode tab


extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
UiRuntime* g_ui = nullptr;
const wchar_t* kUiClass = L"FlowLockUiWindow";


LRESULT CALLBACK UiProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return true;
  switch (m) {
    case WM_SIZE:
      if (g_ui) {
        g_ui->setMinimized(w == SIZE_MINIMIZED);
        if (w != SIZE_MINIMIZED) g_ui->onResize(LOWORD(l), HIWORD(l));
      }
      return 0;
    case WM_SYSCOMMAND:
      if ((w & 0xfff0) == SC_KEYMENU) return 0;
      break;
    case WM_CLOSE:
      if (g_ui) g_ui->requestClose();
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

template <typename T> void Rel(void*& p) {
  if (p) { ((T*)p)->Release(); p = nullptr; }
}

std::string Rate(double bps) {
  char b[48];
  if (bps < 1024) std::snprintf(b, sizeof b, "%.0f B/s", bps);
  else if (bps < 1024 * 1024) std::snprintf(b, sizeof b, "%.1f KB/s", bps / 1024);
  else std::snprintf(b, sizeof b, "%.2f MB/s", bps / 1024 / 1024);
  return b;
}

// The caption is Windows' own strip above the client area. Left alone it is a
// flat system band sitting on top of a glass window, which is what he pointed
// at. These are Windows 11's own window attributes: the caption takes the app's
// colour, its text takes the theme's, and the system backdrop puts the same
// material behind the frame as the app draws inside it. Older Windows ignores
// them and keeps its own caption, which is the safe fallback.
void ApplyWindowMaterial(HWND h, int theme, const Theme& t) {
  if (!h) return;
  BOOL dark = (theme != 1) ? TRUE : FALSE;
  DwmSetWindowAttribute(h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
  // COLORREF is a plain 0x00BBGGRR DWORD; written out so this compiles in the
  // harness, whose Windows stubs carry no GDI colour helpers.
  auto cref = [](const ImVec4& c) -> DWORD {
    DWORD r = (DWORD)std::lround(std::clamp(c.x, 0.f, 1.f) * 255.f);
    DWORD g = (DWORD)std::lround(std::clamp(c.y, 0.f, 1.f) * 255.f);
    DWORD b = (DWORD)std::lround(std::clamp(c.z, 0.f, 1.f) * 255.f);
    return r | (g << 8) | (b << 16);
  };
  DWORD cap = cref(t.bg);
  DWORD txt = cref(t.text);
  DwmSetWindowAttribute(h, 35 /* DWMWA_CAPTION_COLOR */, &cap, sizeof(cap));
  DwmSetWindowAttribute(h, 36 /* DWMWA_TEXT_COLOR */, &txt, sizeof(txt));
  DwmSetWindowAttribute(h, 34 /* DWMWA_BORDER_COLOR */, &cap, sizeof(cap));
  int backdrop = 3;  // DWMSBT_TRANSIENTWINDOW: the same acrylic the app draws over
  DwmSetWindowAttribute(h, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &backdrop, sizeof(backdrop));
}

bool Toggle(const char* id, bool* v, const Theme& t) {
  const float h = ImGui::GetFrameHeight() * 0.78f, w = h * 1.85f;
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ImGui::GetFrameHeight() - h) * 0.5f);
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, ImVec2(w, h));
  bool changed = false;
  if (ImGui::IsItemClicked()) { *v = !*v; changed = true; }
  ImGuiStorage* st = ImGui::GetStateStorage();
  ImGuiID gid = ImGui::GetItemID();
  float target = *v ? 1.f : 0.f;
  float a = st->GetFloat(gid, target);
  a += (target - a) * 0.28f;
  if (std::fabs(target - a) < 0.01f) a = target;
  st->SetFloat(gid, a);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImVec4 off = ImGui::IsItemHovered() ? Mix(t.cardHi, t.dim, 0.35f) : Mix(t.cardHi, t.dim, 0.22f);
  ImVec4 bg = Mix(off, t.accent, a);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(bg), h * 0.5f);
  // An OFF toggle with no edge read as an empty control. A 1px rim in the
  // theme's own line colour gives the track a shape; ON drops the rim.
  if (a < 0.5f)
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.dim, 0.55f)),
                h * 0.5f, 0, 1.0f);
  float cx = p.x + h * 0.5f + a * (w - h);
  // A bright thumb on an OFF toggle reads as ON: gray when off, light when on.
  ImVec4 thumb = Mix(ImVec4(0.55f, 0.58f, 0.56f, 1.0f), ImVec4(0.94f, 0.96f, 0.94f, 1.0f), a);
  dl->AddCircleFilled(ImVec2(cx, p.y + h * 0.5f), h * 0.38f, ImGui::ColorConvertFloat4ToU32(thumb));
  return changed;
}


// Arabic text has to sit against the right edge of its container, the way the
// mock does, and ImGui has no text alignment. A frame-wide flag plus two
// helpers keeps every call site readable: Txt for a line, TxtWrap for a
// paragraph, TxtCell for text inside a table cell.
bool gRtl = false;

// Dear ImGui has neither shaping nor bidi of its own, so every Arabic string it
// draws has to be shaped and reordered first. The interface's own literals go
// through this in Tr(); a name that arrives at runtime - an app, a game's exe, a
// rule's target - reaches the screen here instead, or it is drawn in logical
// order with isolated letters and reads reversed.
std::string RtlText(const std::string& logical) { return gRtl ? ShapeArabicUtf8(logical) : logical; }

// Truncation has to take a whole character. A shaped Arabic glyph is three
// bytes, and cutting one in half draws a box where a letter was.
void PopUtf8(std::string& s) {
  while (!s.empty()) {
    const unsigned char c = (unsigned char)s.back();
    s.pop_back();
    if ((c & 0xC0) != 0x80) break;
  }
}
// The theme the current page is drawn in, for the helpers that style body text
// without being handed one.
const Theme* gBodyTheme = nullptr;

// The four faces the design is set in, loaded at their own sizes: a 12px
// caption produced by shrinking a 15px atlas is what read harsh and blurry.
// Call sites keep writing the size they want against the 15px body, and
// SetSize maps it onto the nearest real face.
ImFont* gCaption = nullptr;  // 12px
ImFont* gTitle = nullptr;    // 20px
ImFont* gHero = nullptr;     // 42px
int gSizeDepth = 0;

void SetSize(float s) {
  if (s > 0.999f && s < 1.001f) {
    while (gSizeDepth > 0) { ImGui::PopFont(); gSizeDepth--; }
    ImGui::SetWindowFontScale(1.0f);
    return;
  }
  while (gSizeDepth > 0) { ImGui::PopFont(); gSizeDepth--; }
  const float px = 15.f * s;
  ImFont* f = nullptr;
  float real = 15.f;
  if (px <= 12.6f && gCaption) { f = gCaption; real = 12.f; }
  else if (px >= 18.f && px < 30.f && gTitle) { f = gTitle; real = 20.f; }
  else if (px >= 30.f && gHero) { f = gHero; real = 42.f; }
  if (f) {
    ImGui::PushFont(f);
    gSizeDepth = 1;
    ImGui::SetWindowFontScale(px / real);
  } else {
    ImGui::SetWindowFontScale(s);
  }
}

bool FirstOnLine() {
  return ImGui::GetCursorPosX() <= ImGui::GetWindowContentRegionMin().x + 0.5f;
}

void Txt(const char* s) {
  if (gRtl && FirstOnLine()) {
    const float w = ImGui::CalcTextSize(s).x;
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    if (maxX - w > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(maxX - w);
  }
  ImGui::TextUnformatted(s);
}

// Right-aligns an item that is not first on its line. A label that follows a
// switch has to sit against the right edge in Arabic, otherwise the row stops
// reading as the mirror of the English one.
void TxtEnd(const char* s) {
  if (gRtl) {
    const float w = ImGui::CalcTextSize(s).x;
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    if (maxX - w > ImGui::GetCursorPosX()) {
      if (FirstOnLine()) ImGui::SetCursorPosX(maxX - w);
      else ImGui::SameLine(maxX - w);
    }
  }
  ImGui::TextUnformatted(s);
}

// A field sits against the right edge in Arabic, under the label that names it.
void ItemRight(float w) {
  if (!gRtl) return;
  const float maxX = ImGui::GetWindowContentRegionMax().x;
  if (maxX - w > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(maxX - w);
}

// Two pieces of text on one line: the first at the reading start, the second
// beside it and optionally smaller. In Arabic the first sits against the right
// edge and the second to its left, and if the pair cannot fit the second drops
// to its own line instead of running under the card edge, which is what a plain
// SameLine produced ("fl-limited.exe 2 MB of 2 MB" came out as "2 0").
// Returns the left edge of the pair so a caller can tell whether a control
// cluster still has room beside it.
float TxtPairCol(const char* first, const ImVec4& cFirst, const char* second, const ImVec4& cSecond,
                 float gap, float secondScale) {
  const float maxX = ImGui::GetWindowContentRegionMax().x;
  const float minX = ImGui::GetWindowContentRegionMin().x;
  const float wFirst = ImGui::CalcTextSize(first).x;
  SetSize(secondScale);
  const float wSecond = ImGui::CalcTextSize(second).x;
  SetSize(1.0f);
  if (!gRtl) {
    const float start = ImGui::GetCursorPosX();
    ImGui::PushStyleColor(ImGuiCol_Text, cFirst);
    ImGui::TextUnformatted(first);
    ImGui::PopStyleColor();
    ImGui::SameLine(0, gap);
    ImGui::PushStyleColor(ImGuiCol_Text, cSecond);
    SetSize(secondScale);
    ImGui::TextUnformatted(second);
    SetSize(1.0f);
    ImGui::PopStyleColor();
    return start;
  }
  const float xFirst = maxX - wFirst;
  const float xSecond = xFirst - gap - wSecond;
  if (xSecond < minX) {
    ImGui::SetCursorPosX(xFirst);
    ImGui::PushStyleColor(ImGuiCol_Text, cFirst);
    ImGui::TextUnformatted(first);
    ImGui::PopStyleColor();
    ImGui::SetCursorPosX(maxX - wSecond);
    ImGui::PushStyleColor(ImGuiCol_Text, cSecond);
    SetSize(secondScale);
    ImGui::TextUnformatted(second);
    SetSize(1.0f);
    ImGui::PopStyleColor();
    return xFirst;
  }
  ImGui::SetCursorPosX(xSecond);
  ImGui::PushStyleColor(ImGuiCol_Text, cSecond);
  SetSize(secondScale);
  ImGui::TextUnformatted(second);
  SetSize(1.0f);
  ImGui::PopStyleColor();
  ImGui::SameLine(xFirst);
  ImGui::PushStyleColor(ImGuiCol_Text, cFirst);
  ImGui::TextUnformatted(first);
  ImGui::PopStyleColor();
  return xSecond;
}

// A row of measured items laid out in the reading direction: English packs them
// from the left, Arabic from the right edge, so the row mirrors instead of
// running off the card. w holds each item's width, gaps the space after it.
float RowW(const float* w, const float* gaps, int n) {
  float t = 0.f;
  for (int k = 0; k < n; k++) t += w[k];
  for (int k = 0; k < n - 1; k++) t += gaps[k];
  return t;
}
float RowX(const float* w, const float* gaps, int n, int i, bool rtl, float startX, float maxX) {
  if (!rtl) {
    float x = startX;
    for (int k = 0; k < i; k++) x += w[k] + gaps[k];
    return x;
  }
  float x = maxX;
  for (int k = 0; k < i && k < n; k++) x -= w[k] + gaps[k];
  return x - w[i];
}
// A labelled button's width, so a mirrored row can be measured before it is drawn.
// "Label###id" draws only the label, so only the label is measured.
float BtnW(const char* label) {
  const char* hash = std::strstr(label, "###");
  const std::string shown = hash ? std::string(label, (size_t)(hash - label)) : std::string(label);
  return ImGui::CalcTextSize(shown.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
}

// One header row: the title at the reading start, one trailing control at the
// reading end, both measured at their own font scales before either is placed.
// A pair that cannot fit drops the control to its own line instead of letting
// a long Arabic label run into the title on a narrow card.
template <typename Fn>
void HeaderRow(const char* title, float titleScale, float trailW, float trailH, float gap,
               const ImVec4& titleCol, Fn&& drawTrail) {
  const float minX = ImGui::GetWindowContentRegionMin().x;
  const float maxX = ImGui::GetWindowContentRegionMax().x;
  const float availW = maxX - minX;
  const float rowY = ImGui::GetCursorPosY();
  SetSize(titleScale);
  const float titleW = ImGui::CalcTextSize(title).x;
  const float titleH = ImGui::GetTextLineHeight();
  SetSize(1.0f);
  const bool fits = (trailW <= 0.f) || (titleW + gap + trailW <= availW);
  const float titleX = gRtl ? (maxX - titleW) : minX;
  ImGui::SetCursorPos(ImVec2(titleX, rowY + (fits && trailH > titleH ? (trailH - titleH) * 0.5f : 0.f)));
  SetSize(titleScale);
  ImGui::PushStyleColor(ImGuiCol_Text, titleCol);
  ImGui::TextUnformatted(title);
  ImGui::PopStyleColor();
  SetSize(1.0f);
  if (trailW <= 0.f) {
    ImGui::SetCursorPosY(rowY + titleH);
    return;
  }
  if (fits) {
    const float trailX = gRtl ? minX : (maxX - trailW);
    ImGui::SetCursorPos(ImVec2(trailX, rowY + (titleH > trailH ? (titleH - trailH) * 0.5f : 0.f)));
    drawTrail();
    ImGui::SetCursorPosY(rowY + std::max(titleH, trailH));
  } else {
    ImGui::SetCursorPosY(rowY + titleH + 6 * (titleH / 15.f));
    if (gRtl) ItemRight(trailW);
    drawTrail();
  }
}

// N buttons in reading order (index 0 at the reading start: left in English,
// right in Arabic). Every x comes from RowX, so nothing is ever placed after a
// right-aligned widget, which is what put the second button past the card edge.
// A row that cannot fit stacks instead of overrunning. Returns the pressed index.
int ButtonRow(const char* const* labels, int count, float gap, bool quietTail = false) {
  float widths[8], gaps[8];
  if (count > 8) count = 8;
  for (int i = 0; i < count; i++) { widths[i] = BtnW(labels[i]); gaps[i] = gap; }
  const float minX = ImGui::GetWindowContentRegionMin().x;
  const float maxX = ImGui::GetWindowContentRegionMax().x;
  const float total = RowW(widths, gaps, count);
  const bool fits = total <= (maxX - minX) + 0.5f;
  const float startX = (gRtl && fits) ? (maxX - total) : minX;
  int clicked = -1;
  for (int k = 0; k < count; k++) {
    const int idx = (gRtl && fits) ? (count - 1 - k) : k;
    if (fits) {
      const float x = RowX(widths, gaps, count, idx, gRtl && fits, startX, maxX);
      if (k == 0) ImGui::SetCursorPosX(x);
      else ImGui::SameLine(x);
    } else if (gRtl) {
      ItemRight(widths[idx]);
    }
    const bool quiet = quietTail && idx > 0;
    if (quiet ? ImGui::SmallButton(labels[idx]) : ImGui::Button(labels[idx])) clicked = idx;
  }
  return clicked;
}

// ImGui only ever draws a window's scrollbar on the right. In Arabic the reading
// direction puts it on the left, so the page scrolls with no bar of its own and
// this draws it on the reading side, where a card that continues is obvious
// instead of hidden behind the text.
void DrawReadingScrollbar(float scale) {
  const float maxY = ImGui::GetScrollMaxY();
  // The bar belongs to a page that actually continues. The content height is
  // taken from the cursor as well, so the bar appears on the first frame the
  // page overflows rather than a frame late.
  const float contentH = ImGui::GetCursorPosY() + ImGui::GetStyle().WindowPadding.y;
  const float viewH = ImGui::GetWindowSize().y;
  const float over = std::max(maxY, contentH - viewH);
  // The content height is known on the first frame the page overflows, but
  // ScrollMaxY is only settled after EndChild. Arming the invisible button on
  // the content height alone left a 10px strip down the reading edge that ate
  // clicks before the page could scroll at all.
  // A page that misses the viewport by a few pixels is not a page that
  // scrolls: the bar for it reads as a stray mark on the background.
  if (over <= 24 * scale || maxY <= 1.0f) return;
  const ImVec2 wp = ImGui::GetWindowPos();
  const float barW = 8 * scale;
  const float inset = 2 * scale;
  const float trackH = std::max(20.f, viewH - inset * 2);
  const float thumbH = std::max(28 * scale, trackH * (viewH / (viewH + over)));
  const float span = std::max(1.f, trackH - thumbH);
  ImGui::SetCursorScreenPos(ImVec2(wp.x + inset, wp.y + inset));
  ImGui::InvisibleButton("##rtlbar", ImVec2(barW, trackH));
  const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
  if (ImGui::IsItemActive() && maxY > 1.0f) {
    const float my = ImGui::GetIO().MousePos.y - (wp.y + inset) - thumbH * 0.5f;
    ImGui::SetScrollY(std::clamp(my / span, 0.f, 1.f) * maxY);
  }
  const float frac = std::clamp(ImGui::GetScrollY() / over, 0.f, 1.f);
  const float y = wp.y + inset + span * frac;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImU32 col = ImGui::ColorConvertFloat4ToU32(
      hot ? ImGui::GetStyleColorVec4(ImGuiCol_ScrollbarGrabActive)
          : ImGui::GetStyleColorVec4(ImGuiCol_ScrollbarGrab));
  dl->AddRectFilled(ImVec2(wp.x + inset, y), ImVec2(wp.x + inset + barW, y + thumbH), col, barW * 0.5f);
}

// The reading-side bar for a region that is not the page: a scrolling card, or
// the table inside it. ImGui always draws its own on the right, so in Arabic
// the region hides that one and this draws the bar where the text starts.
// The track's own x is passed in: a table inside a card starts 22px in from the
// card edge, and drawing from the table's origin put the thumb on the first
// column's text. The 2px inset it used before also poked outside the card's
// rounded corner.
void DrawBarIn(float trackX, float topY, float viewH, float scroll, float maxScroll, float scale) {
  if (maxScroll <= 1.0f) return;
  const float barW = 6 * scale, insetX = 5 * scale, insetY = 10 * scale;
  const float trackH = std::max(20.f, viewH - insetY * 2);
  const float contentH = viewH + maxScroll;
  const float thumbH = std::max(24 * scale, trackH * (viewH / contentH));
  const float span = std::max(1.f, trackH - thumbH);
  const float frac = std::clamp(scroll / maxScroll, 0.f, 1.f);
  const float y = topY + insetY + span * frac;
  ImGui::GetWindowDrawList()->AddRectFilled(
      ImVec2(trackX + insetX, y), ImVec2(trackX + insetX + barW, y + thumbH),
      ImGui::ColorConvertFloat4ToU32(ImGui::GetStyleColorVec4(ImGuiCol_ScrollbarGrab)), barW * 0.5f);
}

// A button that is the first thing on its line goes to the reading start, so in
// Arabic it sits at the right edge instead of the far left.
bool ButtonStart(const char* label) {
  if (gRtl) {
    const float w = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    if (maxX - w > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(maxX - w);
  }
  return ImGui::Button(label);
}

// The one action a page is for, drawn as a filled button you cannot miss. A
// page's primary action used to look like every other control on it, which is
// what he meant by a button that is buried in a list.
bool PrimaryButton(const char* label, const Theme& t, float w, float scale) {
  ImGui::PushStyleColor(ImGuiCol_Button, t.accent);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Mix(t.accent, ImVec4(1, 1, 1, 1), 0.12f));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, Mix(t.accent, ImVec4(0, 0, 0, 1), 0.10f));
  ImGui::PushStyleColor(ImGuiCol_Text, IsLight(t) ? ImVec4(0.07f, 0.09f, 0.10f, 1.0f)
                                                  : ImVec4(0.05f, 0.07f, 0.07f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9 * scale);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(18 * scale, 10 * scale));
  bool hit = ImGui::Button(label, ImVec2(w, 0));
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(4);
  return hit;
}

// A setting row reads as one control: the label at the reading edge and its
// switch immediately beside it. Drawn as a pair, not as a switch at one edge
// and a label pushed to the other, which left a card-wide gap between them.
bool ToggleRow(const char* id, bool* v, const char* label, const Theme& t, float scale) {
  const float maxX = ImGui::GetWindowContentRegionMax().x;
  const float lw = ImGui::CalcTextSize(label).x;
  const float tw = ImGui::GetFrameHeight() * 0.78f * 1.85f;
  const float gap = 12 * scale;
  // The label holds the reading edge and its own switch sits immediately beside
  // it: one control, at the edge the eye starts from.
  if (gRtl) {
    const float labelX = maxX - lw;
    ImGui::AlignTextToFramePadding();
    if (labelX > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(labelX);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), labelX - gap - tw));
    return Toggle(id, v, t);
  }
  const bool changed = Toggle(id, v, t);
  ImGui::SameLine(0, gap);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(label);
  return changed;
}

// A switch with its label after it, as the English pages write them: the
// switch first, the sentence beside it. In Arabic the row has to start from the
// right edge, so the label is placed there and the switch sits immediately to
// its left. Drawing the switch first and only right-aligning the label left a
// gap as wide as the card between a control and the words that name it.
bool ToggleEndRow(const char* id, bool* v, const char* label, const Theme& t, float scale) {
  if (gRtl) {
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    const float lw = ImGui::CalcTextSize(label).x;
    const float tw = ImGui::GetFrameHeight() * 0.78f * 1.85f;
    const float gap = 16 * scale;
    ImGui::AlignTextToFramePadding();
    const float labelX = maxX - lw;
    if (labelX > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(labelX);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), labelX - gap - tw));
    return Toggle(id, v, t);
  }
  const bool changed = Toggle(id, v, t);
  ImGui::SameLine(0, 16 * scale);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(label);
  return changed;
}
// Wraps a paragraph by hand so every line can be placed against the right
// edge; ImGui's own wrapper only ever starts lines at the left margin.
void TxtWrap(const char* s) {
  if (!gRtl) {
    // The same width every caller measures with. TextWrapped resolves its own
    // wrap point from the window rect, so a card that had grown a scrollbar
    // wrapped wider than the height reserved for it and the last line fell off
    // the bottom of the card.
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
    ImGui::TextUnformatted(s);
    ImGui::PopTextWrapPos();
    return;
  }
  const float maxX = ImGui::GetWindowContentRegionMax().x;
  const bool firstOnLine = FirstOnLine();
  const float wrapW = std::max(40.f, firstOnLine ? (maxX - ImGui::GetCursorPosX())
                                                 : ImGui::GetContentRegionAvail().x);
  // Tr() hands back Arabic already shaped and already in visual order, so the
  // words of this string run right to left across the paragraph: splitting it
  // left to right yields the words in reverse reading order, and drawing the
  // pieces top to bottom put the last sentence of a paragraph first. So take the
  // words out, put them back in reading order, pack the lines in that order, and
  // reverse each finished line again only when drawing it, because a line drawn
  // left to right has to carry its words in visual order.
  // Tokens, not words. A run of ASCII words ("Windows Defender Firewall") is
  // one piece in visual order; reversing it word by word put "Firewall" first
  // and dropped the rest onto the next line whenever the phrase wrapped.
  std::vector<std::string> words;
  std::vector<bool> asciiTok;
  {
    const char* p = s;
    while (*p) {
      const char* q = p;
      while (*q && *q != ' ') q++;
      std::string w(p, (size_t)(q - p));
      bool ascii = true;
      for (unsigned char ch : w)
        if (ch >= 0x80) { ascii = false; break; }
      if (ascii && !words.empty() && asciiTok.back()) {
        words.back() += " " + w;
      } else {
        words.push_back(w);
        asciiTok.push_back(ascii);
      }
      p = (*q == ' ') ? q + 1 : q;
    }
  }
  std::reverse(words.begin(), words.end());
  const float spaceW = ImGui::CalcTextSize(" ").x;
  std::vector<std::vector<std::string>> lines;
  std::vector<std::string> line;
  float lineW = 0.f;
  for (const std::string& w : words) {
    const float wW = ImGui::CalcTextSize(w.c_str()).x;
    const float add = line.empty() ? wW : spaceW + wW;
    if (!line.empty() && lineW + add > wrapW) {
      lines.push_back(line);
      line.clear();
      lineW = wW;
    } else {
      lineW += add;
    }
    line.push_back(w);
  }
  if (!line.empty()) lines.push_back(line);
  for (const auto& l : lines) {
    std::string vis;
    for (size_t i = l.size(); i-- > 0;) {
      if (!vis.empty()) vis += ' ';
      vis += l[i];
    }
    const float w = ImGui::CalcTextSize(vis.c_str()).x;
    if (firstOnLine && maxX - w > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(maxX - w);
    ImGui::TextUnformatted(vis.c_str());
  }
}

// Body text: the explanatory paragraphs, notes and hints. A step up in size and
// lifted off the dim tone, because a paragraph set small and grey in Arabic is
// the thing that reads as unfinished.
void TxtBody(const char* s) {
  SetSize(13.5f / 15.f);
  const ImVec4 body = gBodyTheme ? Mix(gBodyTheme->text, gBodyTheme->dim, 0.62f) : ImVec4(0.8f, 0.8f, 0.8f, 1);
  ImGui::PushStyleColor(ImGuiCol_Text, body);
  TxtWrap(s);
  ImGui::PopStyleColor();
  SetSize(1.0f);
}

// Inside a table cell the container is the cell, not the window.
void TxtCell(const char* s) {
  if (gRtl) {
    const float w = ImGui::CalcTextSize(s).x;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (avail - w > 0) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - w);
  }
  ImGui::TextUnformatted(s);
}

void Pill(const char* text, const ImVec4& col, const ImVec4& txt) {
  // The mock's pill: 9px 15px padding, fully round, a 6% white edge and a lit
  // top rim, which is what makes it read as a piece of glass rather than a
  // flat lozenge.
  SetSize(1.0f);
  ImVec2 ts = ImGui::CalcTextSize(text);
  ImVec2 pad(15, 9);
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float s = ImGui::GetFontSize() / 13.f;
  ImVec2 sz(ts.x + pad.x * 2 * s, ts.y + pad.y * 2 * s);
  // A chip that starts a line sits against the reading edge in Arabic, the way
  // every other line of the pane does. A chip that follows a switch keeps the
  // place the row gave it.
  if (gRtl && FirstOnLine()) {
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    if (maxX - sz.x > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(maxX - sz.x);
  }
  p = ImGui::GetCursorScreenPos();
  const float r = sz.y * 0.5f;
  dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::ColorConvertFloat4ToU32(col), r);
  dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(255, 255, 255, 15), r, 0, 1.0f);
  dl->AddLine(ImVec2(p.x + r, p.y + 1.0f), ImVec2(p.x + sz.x - r, p.y + 1.0f), IM_COL32(255, 255, 255, 23),
              1.0f);
  dl->AddText(ImVec2(p.x + pad.x * s, p.y + pad.y * s), ImGui::ColorConvertFloat4ToU32(txt), text);
  SetSize(1.0f);
  ImGui::Dummy(sz);
}

// The mock's command-bar action: a pill with no fill of its own, only a soft
// accent edge and a light accent label.
bool GhostPill(const char* text, const Theme& t) {
  SetSize(1.0f);
  ImVec2 ts = ImGui::CalcTextSize(text);
  ImVec2 pad(16, 9);
  float s = ImGui::GetFontSize() / 13.f;
  ImVec2 sz(ts.x + pad.x * 2 * s, ts.y + pad.y * 2 * s);
  ImVec2 p = ImGui::GetCursorScreenPos();
  bool hit = ImGui::InvisibleButton(text, sz);
  bool hov = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float r = sz.y * 0.5f;
  ImVec4 edge = t.accent;
  edge.w = 0.35f;
  ImVec4 fill = t.accent;
  fill.w = hov ? 0.12f : 0.06f;
  dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::ColorConvertFloat4ToU32(fill), r);
  dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::ColorConvertFloat4ToU32(edge), r, 0, 1.0f);
  dl->AddText(ImVec2(p.x + pad.x * s, p.y + pad.y * s),
              ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.accent, 0.45f)), text);
  SetSize(1.0f);
  return hit;
}

// The rail's icons, drawn from primitives so they carry no bitmap, no atlas
// entry and no scaling artefacts: one line weight, one size, one colour, and
// the same 18px box for every tab.
enum RailIcon { IcApps = 0, IcGame, IcPing, IcLimits, IcHistory, IcDoctor, IcVoice, IcVpn, IcFeatures,
                IcSettings, IcAbout, IcSpeed, IcUpdate };

void DrawIcon(ImDrawList* dl, ImVec2 c, float r, int icon, ImU32 col, float th) {
  auto line = [&](float x0, float y0, float x1, float y1) {
    dl->AddLine(ImVec2(c.x + x0 * r, c.y + y0 * r), ImVec2(c.x + x1 * r, c.y + y1 * r), col, th);
  };
  switch (icon) {
    case IcApps:
      for (int i = 0; i < 4; i++) {
        const float x = (i % 2) ? 0.12f : -0.86f, y = (i / 2) ? 0.12f : -0.86f;
        dl->AddRect(ImVec2(c.x + x * r, c.y + y * r), ImVec2(c.x + (x + 0.74f) * r, c.y + (y + 0.74f) * r), col,
                    0.18f * r, 0, th);
      }
      break;
    case IcGame:
      dl->AddRect(ImVec2(c.x - r, c.y - 0.55f * r), ImVec2(c.x + r, c.y + 0.6f * r), col, 0.62f * r, 0, th);
      line(-0.52f, 0.0f, -0.18f, 0.0f);
      line(-0.35f, -0.17f, -0.35f, 0.17f);
      dl->AddCircleFilled(ImVec2(c.x + 0.46f * r, c.y - 0.1f * r), 0.1f * r, col, 12);
      dl->AddCircleFilled(ImVec2(c.x + 0.72f * r, c.y + 0.12f * r), 0.1f * r, col, 12);
      break;
    case IcPing:
      line(-0.95f, 0.15f, -0.5f, 0.15f);
      line(-0.5f, 0.15f, -0.3f, -0.62f);
      line(-0.3f, -0.62f, -0.02f, 0.72f);
      line(-0.02f, 0.72f, 0.24f, -0.2f);
      line(0.24f, -0.2f, 0.45f, 0.15f);
      line(0.45f, 0.15f, 0.95f, 0.15f);
      break;
    case IcLimits: {
      dl->PathArcTo(ImVec2(c.x, c.y + 0.45f * r), 0.85f * r, 3.1416f, 6.2832f, 24);
      dl->PathStroke(col, 0, th);
      line(0.0f, 0.45f, 0.42f, -0.12f);
      dl->AddCircleFilled(ImVec2(c.x, c.y + 0.45f * r), 0.12f * r, col, 12);
      break;
    }
    case IcHistory:
      dl->AddCircle(c, 0.88f * r, col, 24, th);
      line(0.0f, -0.45f, 0.0f, 0.05f);
      line(0.0f, 0.05f, 0.42f, 0.3f);
      break;
    case IcDoctor:
      dl->AddCircle(ImVec2(c.x - 0.25f * r, c.y - 0.35f * r), 0.42f * r, col, 20, th);
      dl->PathArcTo(ImVec2(c.x + 0.15f * r, c.y - 0.05f * r), 0.55f * r, -1.2f, 1.9f, 20);
      dl->PathStroke(col, 0, th);
      dl->AddCircle(ImVec2(c.x + 0.52f * r, c.y + 0.62f * r), 0.24f * r, col, 16, th);
      break;
    case IcVoice:
      for (int i = 0; i < 5; i++) {
        const float x = -0.72f + i * 0.36f;
        const float hh = (i == 2 ? 0.85f : (i == 1 || i == 3) ? 0.55f : 0.28f);
        line(x, -hh, x, hh);
      }
      break;
    case IcVpn:
      dl->PathLineTo(ImVec2(c.x, c.y - 0.9f * r));
      dl->PathLineTo(ImVec2(c.x + 0.78f * r, c.y - 0.58f * r));
      dl->PathLineTo(ImVec2(c.x + 0.62f * r, c.y + 0.42f * r));
      dl->PathLineTo(ImVec2(c.x, c.y + 0.92f * r));
      dl->PathLineTo(ImVec2(c.x - 0.62f * r, c.y + 0.42f * r));
      dl->PathLineTo(ImVec2(c.x - 0.78f * r, c.y - 0.58f * r));
      dl->PathStroke(col, ImDrawFlags_Closed, th);
      break;
    case IcFeatures:
      line(0.0f, -0.9f, 0.0f, 0.9f);
      line(-0.9f, 0.0f, 0.9f, 0.0f);
      line(-0.5f, -0.5f, 0.5f, 0.5f);
      line(0.5f, -0.5f, -0.5f, 0.5f);
      break;
    case IcSpeed:
      // Down arrow on the left, up arrow on the right: the two numbers the test
      // measures, in the order the page prints them.
      line(-0.55f, -0.72f, -0.55f, 0.55f);
      line(-0.85f, 0.25f, -0.55f, 0.62f);
      line(-0.25f, 0.25f, -0.55f, 0.62f);
      line(0.55f, 0.72f, 0.55f, -0.55f);
      line(0.25f, -0.25f, 0.55f, -0.62f);
      line(0.85f, -0.25f, 0.55f, -0.62f);
      break;
    case IcUpdate:
      // An arrow coming down into a tray: the one shape that says a newer build
      // is waiting to be taken. No cloud, no clock, no lettering.
      line(0.0f, -0.85f, 0.0f, 0.26f);
      line(-0.36f, -0.1f, 0.0f, 0.3f);
      line(0.36f, -0.1f, 0.0f, 0.3f);
      line(-0.78f, 0.34f, -0.78f, 0.66f);
      line(-0.78f, 0.66f, 0.78f, 0.66f);
      line(0.78f, 0.66f, 0.78f, 0.34f);
      break;
    case IcSettings: {
      // An eight-tooth cog: a thick ring for the body, eight teeth standing off
      // it, and a hole in the middle. The six bare spokes it replaces read as a
      // sun, which is not what the word beside it says.
      dl->AddCircle(c, 0.58f * r, col, 28, th * 1.9f);
      for (int i = 0; i < 8; i++) {
        const float a = (float)i * 2.f * 3.14159265f / 8.f;
        const float x0 = std::cos(a) * 0.56f * r, y0 = std::sin(a) * 0.56f * r;
        const float x1 = std::cos(a) * 0.94f * r, y1 = std::sin(a) * 0.94f * r;
        dl->AddLine(ImVec2(c.x + x0, c.y + y0), ImVec2(c.x + x1, c.y + y1), col, th * 2.2f);
      }
      dl->AddCircle(c, 0.22f * r, col, 18, th);
      break;
    }
    default:
      dl->AddCircle(c, 0.88f * r, col, 24, th);
      line(0.0f, -0.15f, 0.0f, 0.5f);
      dl->AddCircleFilled(ImVec2(c.x, c.y - 0.45f * r), 0.09f * r, col, 10);
      break;
  }
}

// The mark an app row carries before its name. A rounded tile in the row's own
// surface with a small window glyph: it reads as "this is an application" and
// carries no lettering, so it never competes with the name beside it.

// A quiet green pulse: a soft halo and a small core, breathing at half a hertz.
// The phase comes from the frame clock and nothing else, so it costs nothing
// while the window is in the tray (the frame loop does not run there) and it
// adds no timer, no thread and no state that has to be saved.
static void DotPulse(ImDrawList* dl, ImVec2 c, const Theme& t, float scale) {
  const float pulse = 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.14159f);
  const float a = 0.45f + 0.55f * pulse;
  dl->AddCircleFilled(c, 7.0f * scale, ImGui::ColorConvertFloat4ToU32(ImVec4(t.good.x, t.good.y, t.good.z, 0.16f * a)), 24);
  dl->AddCircleFilled(c, 3.4f * scale, ImGui::ColorConvertFloat4ToU32(ImVec4(t.good.x, t.good.y, t.good.z, 0.95f * a)), 16);
}

// One row of the nav rail. Drawn by hand instead of with ImGui::Button so the
// label can hug the reading edge (right in Arabic), which is what makes the rail
// read as mirrored rather than translated.
bool RailItem(const char* label, const char* id, bool sel, const Theme& t, float scale, bool rtl,
              float height, bool compact, int icon, bool iconOnly = false, int dot = 0) {
  // The rail carries no mark of its own: no dot, no accent block, nothing filled
  // behind the word. The selected item is simply brighter than the rest, and
  // that brightness is the whole selection signal. Hover lifts a row part of the
  // way toward the selected tone so the rail still answers the pointer.
  const float h = height * scale;
  ImVec2 p = ImGui::GetCursorScreenPos();
  float w = ImGui::GetContentRegionAvail().x;
  ImGui::InvisibleButton(id, ImVec2(w, h));
  const bool hovered = ImGui::IsItemHovered();
  const bool hit = ImGui::IsItemClicked();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const Tok k = Tokens(t);
  // The pointer's answer is a soft wash that fades in, never a hard block:
  // the row lifts toward the selected tone over a few frames.
  ImGuiStorage* store = ImGui::GetStateStorage();
  const ImGuiID gid = ImGui::GetItemID();
  const float target = hovered ? 1.0f : 0.0f;
  float a = store->GetFloat(gid, target);
  a += (target - a) * 0.22f;
  if (std::fabs(target - a) < 0.01f) a = target;
  store->SetFloat(gid, a);
  const float rad = 12 * scale;
  if (sel) {
    ImVec4 fill = k.chip;
    fill.w *= 1.35f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(fill), rad);
    ImVec4 edge = k.line2;
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(edge), rad, 0, 1.0f);
    // The mark that says which page you are on: a lit dot in the rail gutter,
    // on the reading edge, plus the accent on the icon.
    const float dx = rtl ? (p.x + w - 3 * scale) : (p.x + 3 * scale);
    dl->AddCircleFilled(ImVec2(dx, p.y + h * 0.5f), 2.4f * scale,
                        ImGui::ColorConvertFloat4ToU32(t.accent), 12);
  } else if (a > 0.01f) {
    ImVec4 fill = k.hot;
    fill.w *= a;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(fill), rad);
  }
  const float iconR = 9 * scale;
  if (iconOnly) {
    // Icons alone: the label is what a narrow rail cannot afford, and the icon
    // column keeps every page one click away.
    const float cx = p.x + w * 0.5f;
    const ImVec4 ic = sel ? t.accent : Mix(t.dim, t.text, 0.15f + 0.35f * a);
    DrawIcon(dl, ImVec2(cx, p.y + h * 0.5f), iconR, icon, ImGui::ColorConvertFloat4ToU32(ic),
             sel ? 1.7f * scale : 1.5f * scale);
    if (dot) DotPulse(dl, ImVec2(cx + iconR * 0.92f, p.y + h * 0.5f - iconR * 0.92f), t, scale);
    return hit;
  }
  SetSize(compact ? (12.f / 15.f) : 1.0f);
  ImVec2 ts = ImGui::CalcTextSize(label);
  const float pad = 14 * scale;
  const float iconGap = 11 * scale;
  const float room = w - 2 * pad - 2 * iconR - iconGap;
  if (ts.x > room && room > 1) {
    SetSize((compact ? (12.f / 15.f) : 1.0f) * room / ts.x);
    ts = ImGui::CalcTextSize(label);
  }
  // The icon holds the reading edge and the word follows it, in both
  // directions: a sidebar whose icon trails the label reads as a list of
  // sentences, and in Arabic the trailing icon wandered with every label
  // width instead of standing in one column.
  const float iconX = rtl ? (p.x + w - pad - iconR) : (p.x + pad + iconR);
  const float labelX = rtl ? (iconX - iconGap - ts.x) : (iconX + iconR + iconGap);
  const ImVec4 txtc = sel ? t.text : Mix(t.dim, t.text, 0.35f + 0.4f * a);
  const ImVec4 iconc = sel ? t.accent : Mix(t.dim, t.text, 0.15f + 0.35f * a);
  DrawIcon(dl, ImVec2(iconX, p.y + h * 0.5f), iconR, icon, ImGui::ColorConvertFloat4ToU32(iconc),
           sel ? 1.7f * scale : 1.5f * scale);
  dl->AddText(ImVec2(labelX, p.y + (h - ts.y) * 0.5f), ImGui::ColorConvertFloat4ToU32(txtc), label);
  // The mark sits on the row's trailing edge, opposite the icon, so it never
  // collides with the label in either direction.
  if (dot) DotPulse(dl, ImVec2(rtl ? (p.x + 11 * scale) : (p.x + w - 11 * scale), p.y + h * 0.5f), t, scale);
  SetSize(1.0f);
  return hit;
}


// On the light palettes a 5.5% white hairline over a white card is invisible,
// so the two panes on the Apps screen merged into one flat sheet with the
// page showing through the gutter as the only structure. Light cards get a
// dark hairline instead, and no white wash on top of an already-white surface.
static bool CardIsLight(const ImVec4& card) {
  return (0.2126f * card.x + 0.7152f * card.y + 0.0722f * card.z) > 0.6f;
}
static ImVec4 CardEdge(const Theme& t) {
  return CardIsLight(t.card) ? ImVec4(0.0f, 0.0f, 0.0f, 0.08f) : ImVec4(1, 1, 1, 0.028f);
}
// ImGui only strokes a child's border when the child was opened with the
// border flag, and this build never passes it, so PushStyleColor(Border) alone
// drew nothing: on the light palettes two cards side by side merged into one
// sheet with no seam. CardBegin records the edge here and CardEnd strokes the
// rounded rect itself, which works for fixed and auto-sized cards alike.
// A card's own frame, kept on a stack. It used to be three file-scope globals,
// so a nested child overwrote the outer card's radius and edge and CardEnd drew
// the outer pane with whatever the innermost one had set.
struct CardFrame {
  ImVec2 min, max;
  ImVec4 edge;
  float rad;
  float scale;
};
static std::vector<CardFrame> g_cardStack;

// A pane of glass: rounded, hairline border, and a 1px light line along its top
// edge so the surface reads as lit from above instead of as a flat rectangle.
void CardBegin(const char* id, ImVec2 size, const Theme& t, float scale, bool scroll = false,
               ImVec4 tint = ImVec4(0, 0, 0, 0), float tintAmt = 0.f) {
  // A card that carries a verdict tints its own surface instead of nesting a
  // second pane inside it: two frames for one statement read as a bug.
  ImGui::PushStyleColor(ImGuiCol_ChildBg, tintAmt > 0.f ? Mix(t.card, tint, tintAmt) : t.card);
  // The mock's card is not a stroke of the theme colour: it is a 2.8% white
  // hairline, which reads as soft glass on any palette. The 1px white line
  // along the top edge is gone: that specular streak is what made every pane
  // look metallic instead of matte.
  const ImVec4 edge = CardEdge(t);
  ImGui::PushStyleColor(ImGuiCol_Border, edge);
  const float rad = 16 * scale;
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rad);
  ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * scale, 16 * scale));
  ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding,
                    (scroll || !gRtl) ? 0 : ImGuiWindowFlags_NoScrollbar);
  ImVec2 p = ImGui::GetWindowPos();
  const float w = ImGui::GetWindowWidth();
  g_cardStack.push_back({p, ImVec2(p.x + w, p.y + ImGui::GetWindowHeight()), edge, rad, scale});
}

// A card that grows with its contents: used where a screen is a stack of
// groups rather than two panes side by side.
void CardBeginAuto(const char* id, float w, const Theme& t, float scale) {
  ImGui::PushStyleColor(ImGuiCol_ChildBg, t.card);
  const ImVec4 edge = CardEdge(t);
  ImGui::PushStyleColor(ImGuiCol_Border, edge);
  const float rad = 16 * scale;
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rad);
  ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * scale, 20 * scale));
  ImGui::BeginChild(id, ImVec2(w, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
  ImVec2 p = ImGui::GetWindowPos();
  const float ww = ImGui::GetWindowWidth();
  g_cardStack.push_back({p, ImVec2(p.x + ww, p.y + ImGui::GetWindowHeight()), edge, rad, scale});
}

// The mock's card heading: the title in the accent, with a small muted note
// pinned to the far edge of the same line.
void CardTitle(const char* title, const char* meta, const Theme& t, float scale) {
  // The mock keeps its hierarchy in one place: the hero number is the only
  // display type on the screen. A card title is a small muted step above the
  // body - not accent, not display - so nothing competes with the number.
  const bool hasMeta = meta && *meta;
  float metaW = 0.f, metaH = 0.f;
  if (hasMeta) {
    SetSize(12.5f / 15.f);
    metaW = ImGui::CalcTextSize(meta).x;
    metaH = ImGui::GetTextLineHeight();
    SetSize(1.0f);
  }
  HeaderRow(title, 14.f / 15.f, metaW, metaH, 12 * scale, Mix(t.text, t.dim, 0.25f), [&]() {
    SetSize(12.5f / 15.f);
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::TextUnformatted(meta);
    ImGui::PopStyleColor();
    SetSize(1.0f);
  });
  ImGui::Dummy(ImVec2(0, 8 * scale));
}

// The hairline between two rows of a list card, the way the mock separates
// the app rows: 6px of air above and below a 1px 5% white line.
void RowSep(float scale) {
  // 2px of air over a 1px 3% line and 2px under it. 6px either side plus the
  // window's own item spacing turned every separator into a 25-33px gap, which
  // is what made stacked cards feel choppy rather than calm.
  ImGui::Dummy(ImVec2(0, 2 * scale));
  ImVec2 p = ImGui::GetCursorScreenPos();
  float w = ImGui::GetContentRegionAvail().x;
  ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 0.5f), ImVec2(p.x + w, p.y + 0.5f),
                                      IM_COL32(255, 255, 255, 8), 1.0f);
  ImGui::Dummy(ImVec2(0, 2 * scale));
}

void CardEnd() {
  // Stroked into the parent's draw list, after the child closes: a 1px line
  // drawn inside the child sits half outside its clip rect and comes back as a
  // faint half-pixel, which is the same invisible seam in the end.
  const ImVec2 p = ImGui::GetWindowPos();
  const ImVec2 sz = ImGui::GetWindowSize();
  const float cardScroll = ImGui::GetScrollY();
  const float cardMax = ImGui::GetScrollMaxY();
  ImGui::EndChild();
  CardFrame f{p, ImVec2(p.x + sz.x, p.y + sz.y), CardEdge(GetTheme(0)), 16.0f, 1.0f};
  if (!g_cardStack.empty()) {
    f = g_cardStack.back();
    g_cardStack.pop_back();
  }
  // A pixel or two of overflow is a rounding artefact, not a list that
  // continues: drawing the bar for it put a scrollbar on cards with nothing to
  // scroll.
  if (gRtl && cardMax > 2.0f * f.scale) DrawBarIn(f.min.x, f.min.y, sz.y, cardScroll, cardMax, f.scale);
  ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y),
                                     ImGui::ColorConvertFloat4ToU32(f.edge), f.rad, 0, 1.0f);
  ImGui::PopStyleVar(3);
  ImGui::PopStyleColor(2);
}

// The segmented choice, defined further down with the other controls: the
// Game screen uses it before its definition.
bool SegN(const char* id, int* v, const Theme& t, float scale, const char* const* labels, int n,
            bool quiet = false, bool selfPlace = true);

// The mono face the mock sets every number in. The free helpers below cannot
// reach the class member, so the handle is mirrored at file scope when the
// font atlas is built.
ImFont* gMono = nullptr;

void SpeedCell(double bps, double scaleMax, const Theme& t, bool stale) {
  // The mock shows throughput as a mono number and nothing else; the row is
  // 32px tall, so the old inline bar had nowhere honest to sit. The number is
  // set flush to the reading end of its cell so a column of them stacks on the
  // decimal point instead of floating under a left-aligned header.
  (void)scaleMax;
  // A frozen number must never read as a live one: with the service gone the
  // cell is a dash, not the last rate that reached this window.
  std::string s = stale ? std::string("-") : Rate(bps);
  ImGui::PushStyleColor(ImGuiCol_Text, stale ? Mix(t.dim, t.card, 0.45f) : Mix(t.dim, t.text, 0.25f));
  ImFont* mono = gMono;
  if (mono) ImGui::PushFont(mono);
  SetSize(12.f / 15.f);
  {
    const float tw = ImGui::CalcTextSize(s.c_str()).x;
    const float room = ImGui::GetContentRegionAvail().x;
    if (room > tw) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (gRtl ? 0.0f : room - tw));
  }
  Txt(s.c_str());
  SetSize(1.0f);
  if (mono) ImGui::PopFont();
  ImGui::PopStyleColor();
}
}  // namespace

void SetAutostart(bool on) {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring cmd;
  if (on)
    cmd = L"schtasks.exe /Create /TN \"FlowLock\" /TR \"\\\"" + std::wstring(exe) +
          L"\\\" --tray\" /SC ONLOGON /RL HIGHEST /F";
  else
    cmd = L"schtasks.exe /Delete /TN \"FlowLock\" /F";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(0);
  if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
}

bool UiRuntime::createDevice() {
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 2;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd_;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
  D3D_FEATURE_LEVEL fl;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  IDXGISwapChain* sc = nullptr;
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                             D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);
  if (FAILED(hr))
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                       &sd, &sc, &dev, &fl, &ctx);
  if (FAILED(hr)) return false;
  sc_ = sc;
  dev_ = dev;
  ctx_ = ctx;
  createRtv();
  return true;
}

void UiRuntime::createRtv() {
  Rel<ID3D11RenderTargetView>(rtv_);
  ID3D11Texture2D* back = nullptr;
  ((IDXGISwapChain*)sc_)->GetBuffer(0, IID_PPV_ARGS(&back));
  ID3D11RenderTargetView* rtv = nullptr;
  ((ID3D11Device*)dev_)->CreateRenderTargetView(back, nullptr, &rtv);
  back->Release();
  rtv_ = rtv;
}

void UiRuntime::onResize(UINT w, UINT h) {
  pendW_ = w;
  pendH_ = h;
}

bool UiRuntime::create(HINSTANCE inst, AppState* st) {
  inst_ = inst;
  st_ = st;
  limitsPill_ = st->limitsDemo;
  g_ui = this;
  closeRequested_ = false;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = UiProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
  wc.lpszClassName = kUiClass;
  RegisterClassExW(&wc);
  UINT dpi = GetDpiForSystem();
  scale_ = dpi / 96.0f;
  // The window is sized 1040x680 times the scale. On the 1024x768 machine that
  // takes the screenshots a 175% system DPI asked for an 1820x1190 window, the
  // desktop clamped it to the screen, and every shot came out at a 585x439
  // layout instead of the size the mock was drawn at. The harness pins the
  // scale so the pictures show the window a person actually gets.
  if (const char* ov = std::getenv("FLOWLOCK_UI_SCALE")) {
    float v = (float)std::atof(ov);
    if (v >= 0.5f && v <= 4.0f) scale_ = v;
  }
  int w = (int)(1040 * scale_), h = (int)(680 * scale_);
  // A narrow window is what makes the rail drop to icons alone, so the tour
  // asks for one when the shot is about that rail.
  if (st_->winW > 0 && st_->winH > 0) {
    w = (int)(st_->winW * scale_);
    h = (int)(st_->winH * scale_);
  }
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  int x = wa.left + ((wa.right - wa.left) - w) / 2, y = wa.top + ((wa.bottom - wa.top) - h) / 2;
  wchar_t winTitle[64];
  std::swprintf(winTitle, 64, L"FlowLock %hs", FLOWLOCK_VERSION);
  hwnd_ = CreateWindowExW(0, kUiClass, winTitle, WS_OVERLAPPEDWINDOW, x, y, w, h, nullptr, nullptr, inst,
                          nullptr);
  if (!hwnd_) return false;
  if (!createDevice()) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
    return false;
  }
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  // Three sizes, and only three: 12 for captions and secondary labels, 15 for
  // body, 20 for card titles and display numbers. The atlas is built at 15, so
  // 1.0 is body and every other size is expressed against 15.
  const float fs = 15.0f * scale_;
  static const ImWchar arRanges[] = {0x0600, 0x06FF, 0xFB50, 0xFDFF, 0xFE70, 0xFEFF, 0};
  auto hasFace = [](const wchar_t* p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; };
  // The design is set in Inter and Noto Sans Arabic, and those two ship in
  // assets\fonts next to the exe: the same faces the mock was drawn in, on any
  // Windows that has the folder. A source run or a stripped install has no
  // folder, and then the system faces are used instead - Segoe UI, and Tahoma
  // for Arabic, which carries the presentation forms this build shapes into.
  std::wstring faceDir;
  {
    wchar_t exePath[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
      std::wstring p(exePath);
      const size_t slash = p.find_last_of(L"\\/");
      if (slash != std::wstring::npos) faceDir = p.substr(0, slash) + L"\\assets\\fonts\\";
    }
  }
  auto bundledFace = [&](const wchar_t* name, std::string& store) -> const char* {
    if (faceDir.empty()) return nullptr;
    const std::wstring full = faceDir + name;
    if (!hasFace(full.c_str())) return nullptr;
    char narrow[MAX_PATH * 3];
    const int got = WideCharToMultiByte(CP_UTF8, 0, full.c_str(), -1, narrow, sizeof narrow, nullptr, nullptr);
    if (got <= 0) return nullptr;
    store.assign(narrow);
    return store.c_str();
  };
  static std::string faceRegular, faceLight, faceSemi, faceArabic;
  const char* uiRegular = bundledFace(L"Inter-Regular.ttf", faceRegular);
  if (!uiRegular) uiRegular = hasFace(L"C:\\Windows\\Fonts\\segoeui.ttf") ? "C:\\Windows\\Fonts\\segoeui.ttf" : nullptr;
  const char* uiLight = bundledFace(L"Inter-Light.ttf", faceLight);
  if (!uiLight) uiLight = hasFace(L"C:\\Windows\\Fonts\\segoeuil.ttf") ? "C:\\Windows\\Fonts\\segoeuil.ttf" : nullptr;
  const char* uiSemi = bundledFace(L"Inter-SemiBold.ttf", faceSemi);
  if (!uiSemi) uiSemi = uiRegular;
  const char* arFace = bundledFace(L"NotoSansArabic-Regular.ttf", faceArabic);
  if (!arFace)
    arFace = hasFace(L"C:\\Windows\\Fonts\\tahoma.ttf") ? "C:\\Windows\\Fonts\\tahoma.ttf"
             : hasFace(L"C:\\Windows\\Fonts\\arial.ttf") ? "C:\\Windows\\Fonts\\arial.ttf"
                                                            : nullptr;
  // Every size the design uses is a real face in the atlas. One 15px atlas
  // stretched to 12 and 20 blurred the hinting, and a caption drawn at its own
  // size is the difference between quiet type and harsh type. Arabic is merged
  // into each face, so none of them can fall back to "?".
  auto addFace = [&](const char* file, float px) -> ImFont* {
    ImFont* f = file ? io.Fonts->AddFontFromFileTTF(file, px, nullptr, io.Fonts->GetGlyphRangesDefault()) : nullptr;
    if (!f) f = io.Fonts->AddFontDefault();
    if (arFace) {
      // Arabic sits smaller than Latin at the same nominal size in every face
      // we ship: measured on screen, its ink came out at two thirds of the
      // Latin cap height. The merge is the only place that can be corrected,
      // so the Arabic face is rasterised a step larger and the two scripts
      // then hold the same optical size.
      ImFontConfig mc;
      mc.MergeMode = true;
      io.Fonts->AddFontFromFileTTF(arFace, px * 1.15f, &mc, arRanges);
    }
    return f;
  };
  ImFont* base = addFace(uiRegular, fs);
  gCaption = addFace(uiRegular, 12.0f * scale_);
  gTitle = addFace(uiSemi ? uiSemi : uiRegular, 20.0f * scale_);
  // Every number the mock sets is in a mono face (Noto Sans Mono in the CSS).
  // Consolas is the closest thing Windows ships, with Arabic merged in: a
  // number cell that carried an Arabic unit came out as rows of "?".
  {
    ImFont* mono = hasFace(L"C:\\Windows\\Fonts\\consola.ttf")
                       ? io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\consola.ttf", fs, nullptr,
                                                     io.Fonts->GetGlyphRangesDefault())
                       : nullptr;
    if (mono && arFace) {
      ImFontConfig mc;
      mc.MergeMode = true;
      io.Fonts->AddFontFromFileTTF(arFace, fs, &mc, arRanges);
    }
    monoFont_ = mono;
    gMono = mono;
  }
  // The mock sets the ping reading at 42px in a light weight: a scaled-up body
  // face reads bulky, so the reading gets a light face at its own size.
  {
    ImFont* hero = addFace(uiLight ? uiLight : uiRegular, 42.0f * scale_);
    heroFont_ = hero ? hero : base;
    gHero = heroFont_;
  }
  ImGui_ImplWin32_Init(hwnd_);
  ImGui_ImplDX11_Init((ID3D11Device*)dev_, (ID3D11DeviceContext*)ctx_);
  appliedTheme_ = -1;
  tab_ = st->startTab;
  if (st->demoDoctor > 0) doctor_.demo(st->demoDoctor);
  else if (st->autoDoctor > 0) doctor_.start(st->autoDoctor);
  ShowWindow(hwnd_, SW_SHOWNORMAL);
  UpdateWindow(hwnd_);
  SetForegroundWindow(hwnd_);
  return true;
}

void UiRuntime::destroy() {
  if (!hwnd_) return;
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  Rel<ID3D11RenderTargetView>(rtv_);
  Rel<IDXGISwapChain>(sc_);
  Rel<ID3D11DeviceContext>(ctx_);
  Rel<ID3D11Device>(dev_);
  // Every icon texture belongs to the device that is now gone: dropping them
  // here is what keeps a later device from being handed a dead view.
  AppIconsForget();
  DestroyWindow(hwnd_);
  hwnd_ = nullptr;
  g_ui = nullptr;
  rows_.clear();
  rows_.shrink_to_fit();
  // The History page keeps its own copies: the day table, the connection log and
  // the list of apps that have history. They are the largest things the window
  // holds, and the tray-only state is what keeps FlowLock small. The refresh
  // stamps go back to -1 with them, so the next visit asks the service again
  // instead of drawing an empty table from a timestamp that still looks fresh.
  histDays_.clear();
  histDays_.shrink_to_fit();
  connRows_.clear();
  connRows_.shrink_to_fit();
  histApps_.clear();
  histApps_.shrink_to_fit();
  histAt_ = -1;
  connAt_ = -1;
}

void UiRuntime::focus() {
  if (!hwnd_) return;
  if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
  SetForegroundWindow(hwnd_);
}

void UiRuntime::frame() {
  if (!hwnd_) return;
  if (minimized_) { Sleep(80); return; }
  if (pendW_ && pendH_) {
    Rel<ID3D11RenderTargetView>(rtv_);
    ((IDXGISwapChain*)sc_)->ResizeBuffers(0, pendW_, pendH_, DXGI_FORMAT_UNKNOWN, 0);
    createRtv();
    pendW_ = pendH_ = 0;
  }
  int theme;
  {
    std::lock_guard<std::mutex> lk(st_->cfg->m);
    theme = st_->cfg->theme;
  }
  if (theme != appliedTheme_) {
    ApplyTheme(theme, scale_);
    appliedTheme_ = theme;
    ApplyWindowMaterial(hwnd_, theme, GetTheme(theme));
  }
  ImGui_ImplDX11_NewFrame();
  ImGui_ImplWin32_NewFrame();
  ImGui::NewFrame();
  draw();
  ImGui::Render();
  const Theme& t = GetTheme(theme);
  const float clear[4] = {t.bg.x, t.bg.y, t.bg.z, 1.f};
  ID3D11RenderTargetView* rtv = (ID3D11RenderTargetView*)rtv_;
  ID3D11DeviceContext* ctx = (ID3D11DeviceContext*)ctx_;
  ctx->OMSetRenderTargets(1, &rtv, nullptr);
  ctx->ClearRenderTargetView(rtv, clear);
  ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  ((IDXGISwapChain*)sc_)->Present(1, 0);
}

// A tinted band under the top bar for the states that change what the app can
// do: panic mute, light mode, a driver that did not load, a tunnel that is up.
// Each one carries the action that gets out of it, so a state is never a dead
// end with no way back.
bool Banner(const char* title, const char* body, const char* act, const Theme& t, float scale, ImVec4 tint) {
  const float w = ImGui::GetContentRegionAvail().x;
  const float padX = 14 * scale, padY = 12 * scale;
  const float actW = act ? ImGui::CalcTextSize(act).x + 26 * scale : 0.f;
  SetSize(12.f / 15.f);
  const float bodyW = w - 2 * padX - (act ? actW + 16 * scale : 0.f);
  const float bodyH = ImGui::CalcTextSize(body, nullptr, false, bodyW).y;
  SetSize(1.0f);
  const float titleH = ImGui::GetTextLineHeight();
  const float h = padY * 2 + titleH + 5 * scale + bodyH;
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.card, tint, 0.16f)),
                    10 * scale);
  dl->AddRect(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.card, tint, 0.34f)),
              10 * scale, 0, 1.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, Mix(tint, ImVec4(1, 1, 1, 1), 0.30f));
  ImGui::SetCursorScreenPos(ImVec2(p.x + padX, p.y + padY));
  Txt(title);
  ImGui::PopStyleColor();
  ImGui::SetCursorScreenPos(ImVec2(p.x + padX, p.y + padY + titleH + 5 * scale));
  ImGui::PushTextWrapPos(p.x + padX + bodyW);
  ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.dim, t.text, 0.35f));
  ImGui::TextUnformatted(body);
  ImGui::PopStyleColor();
  ImGui::PopTextWrapPos();
  bool pressed = false;
  if (act) {
    const float bx = gRtl ? (p.x + padX) : (p.x + w - padX - actW);
    ImGui::SetCursorScreenPos(ImVec2(bx, p.y + (h - ImGui::GetFrameHeight()) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_Button, Mix(t.card, tint, 0.42f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Mix(t.card, tint, 0.58f));
    ImGui::PushStyleColor(ImGuiCol_Text, t.text);
    if (ImGui::Button(act, ImVec2(actW, 0))) pressed = true;
    ImGui::PopStyleColor(3);
  }
  ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 8 * scale));
  ImGui::Dummy(ImVec2(w, 0));
  return pressed;
}

// A list with nothing in it still has to say what would be here and why it is
// not, otherwise an empty card reads as a failed load.
void EmptyState(const char* title, const char* body, const Theme& t, float scale) {
  const float w = ImGui::GetContentRegionAvail().x;
  const float padX = 16 * scale, padY = 14 * scale;
  SetSize(12.f / 15.f);
  const float bodyH = ImGui::CalcTextSize(body, nullptr, false, w - 2 * padX).y;
  SetSize(1.0f);
  const float titleH = ImGui::GetTextLineHeight();
  const float h = padY * 2 + titleH + 6 * scale + bodyH;
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.card, t.bg, 0.35f)),
                    10 * scale);
  ImGui::PushStyleColor(ImGuiCol_Text, t.text);
  ImGui::SetCursorScreenPos(ImVec2(p.x + padX, p.y + padY));
  Txt(title);
  ImGui::PopStyleColor();
  ImGui::SetCursorScreenPos(ImVec2(p.x + padX, p.y + padY + titleH + 6 * scale));
  ImGui::PushTextWrapPos(p.x + w - padX);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  ImGui::TextUnformatted(body);
  ImGui::PopStyleColor();
  ImGui::PopTextWrapPos();
  ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 6 * scale));
  ImGui::Dummy(ImVec2(w, 0));
}

// "Measure now" turns into the thing it started: a running bar with the label
// that says what is happening, instead of a button that looks idle.
void MeasureControl(Backend* eng, int lang, float scale) {
  if (eng->measuringLine()) {
    ImGui::ProgressBar(-1.0f * (float)ImGui::GetTime(), ImVec2(150 * scale, 0), Tr("lim_measuring", lang));
    return;
  }
  if (ImGui::Button(Tr("lim_measure", lang))) eng->measureLineNow();
}

// Elevated check and the one-click way back. A driver that will not install is
// almost always a permission problem, so the fix is offered, not described.
bool IsElevated() {
  HANDLE tok = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
  TOKEN_ELEVATION el{};
  DWORD n = 0;
  const bool ok = GetTokenInformation(tok, TokenElevation, &el, sizeof el, &n) && el.TokenIsElevated;
  CloseHandle(tok);
  return ok;
}

void RelaunchElevated() {
  wchar_t exe[MAX_PATH];
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof sei;
  sei.lpVerb = L"runas";
  sei.lpFile = exe;
  sei.nShow = SW_SHOWNORMAL;
  ShellExecuteExW(&sei);
}

void UiRuntime::draw() {
  double now = ImGui::GetTime();
  if (now - lastRows_ > 0.25) {
    // Stable row order: rows keep their first-seen positions, apps that just
    // appeared append at the bottom, and apps that left drop out without
    // moving the rest. A raw snapshot comes from unordered maps, so taking it
    // as-is made the list re-sort and jump under the user's cursor.
    auto snap = st_->eng->snapshot();
    std::vector<ProcRow> merged;
    merged.reserve(rows_.size() + snap.size());
    for (const auto& old : rows_) {
      auto it = std::find_if(snap.begin(), snap.end(),
                             [&](const ProcRow& r) { return r.name == old.name; });
      if (it != snap.end()) {
        merged.push_back(*it);
        snap.erase(it);
      }
    }
    for (const auto& r : snap) merged.push_back(r);
    rows_ = std::move(merged);
    lastRows_ = now;
  }
  int lang = 0, theme = 0;
  {
    std::lock_guard<std::mutex> lk(st_->cfg->m);
    lang = st_->cfg->lang;
    theme = st_->cfg->theme;
  }
  gBodyTheme = &GetTheme(theme);
  const Theme& t = GetTheme(theme);
  gRtl = (lang == 1);
  ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->Pos);
  ImGui::SetNextWindowSize(vp->Size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20 * scale_, 18 * scale_));
  ImGui::Begin("##root", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImGui::PopStyleVar(2);
  // The mock lights the window from a point at 78% across its top edge and
  // fades out to the base colour. ImDrawList has no radial gradient, so the
  // glow is a stack of concentric circles whose alphas add up to the same
  // ramp - one step is nearly invisible, fourteen of them read as a wash.
  {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 a = vp->Pos, b = ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    dl->AddRectFilled(a, b, ImGui::ColorConvertFloat4ToU32(t.bg));
    // Three soft washes: mint at the reading start, periwinkle at the far end,
    // warm sand rising from the bottom. ImDrawList has no radial gradient, so
    // each wash is a stack of one low-alpha disc: the centre collects every
    // layer and the rim only the outermost, which is the ramp a gradient gives.
    const bool light = IsLight(t);
    auto orb = [&](float fx, float fy, float radius, ImVec4 col, float peak) {
      const ImVec2 c(vp->Pos.x + vp->Size.x * fx, vp->Pos.y + vp->Size.y * fy);
      const int a = (int)(peak * 7.0f + 0.5f);
      const ImU32 u = IM_COL32((int)(col.x * 255), (int)(col.y * 255), (int)(col.z * 255), a);
      const int steps = 14;
      for (int i = 0; i < steps; i++) {
        const float k = 1.0f - (float)i / steps;
        dl->AddCircleFilled(c, radius * (0.30f + 0.70f * k), u, 64);
      }
    };
    orb(0.10f, 0.02f, vp->Size.x * 0.62f, ImVec4(0.37f, 0.84f, 0.72f, 1.f), light ? 1.6f : 1.0f);
    orb(0.92f, 0.10f, vp->Size.x * 0.58f, ImVec4(0.38f, 0.47f, 0.86f, 1.f), light ? 1.5f : 0.95f);
    orb(0.52f, 1.05f, vp->Size.x * 0.66f, ImVec4(0.90f, 0.78f, 0.55f, 1.f), light ? 1.7f : 0.9f);
  }
  drawTopBar();
  ImGui::Dummy(ImVec2(0, 8 * scale_));
  // The states that change what the app can do, each with its own way out. A
  // grace of three seconds keeps the first frames of a launch from flashing an
  // engine banner before the service has answered.
  if (st_->eng && (st_->eng->panic() || st_->bannerDemo == 4)) {
    if (Banner(Tr("ban_panic_t", lang), Tr("ban_panic_b", lang), Tr("ban_restore", lang), t, scale_,
               t.danger))
      st_->eng->setPanic(false);
  }
  if (st_->bannerDemo == 1 ||
      (!st_->engineOk && !st_->driverOff && !st_->lightMode && ImGui::GetTime() > 3.0)) {
    const char* body = st_->engineErr.empty() ? Tr("ban_engine_b", lang) : st_->engineErr.c_str();
    if (Banner(Tr("ban_engine_t", lang), body, IsElevated() ? nullptr : Tr("ban_elevate", lang), t, scale_,
               t.accent2))
      RelaunchElevated();
  }
  if (st_->bannerDemo == 2 || (st_->lightMode && st_->bannerDemo == 0)) {
    if (Banner(Tr("ban_light_t", lang), Tr("light_note", lang), Tr("ban_open_settings", lang), t, scale_,
               t.accent2))
      tab_ = 6;
  } else if (st_->driverOff && st_->bannerDemo == 0) {
    if (Banner(Tr("ban_drv_t", lang), Tr("drv_off_note", lang), Tr("ban_open_settings", lang), t, scale_,
               t.accent2))
      tab_ = 6;
  }
  if (st_->bannerDemo == 3 || (tab_ != 5 && vpn::GetState() == vpn::State::Connected)) {
    if (Banner(Tr("ban_vpn_t", lang), Tr("ban_vpn_b", lang), Tr("ban_open_vpn", lang), t, scale_, t.accent))
      tab_ = 5;
  }
  // A window too narrow to give the rail and the page a share each gets an
  // icon-only rail: at 200% in a small window the labels were taking half the
  // width and the page had none left for its own content.
  const float logicalW = ImGui::GetIO().DisplaySize.x / scale_;
  // The compact layout is a structural choice, not a colour: it runs the rail
  // icon-only and gives the width back to the page, whatever the window size.
  int uiLayout = 0;
  {
    std::unique_lock<std::mutex> lk(st_->cfg->m);
    uiLayout = st_->cfg->uiLayout;
  }
  const bool narrow = logicalW < 820.f || uiLayout == 1;
  const float railW = (narrow ? 64.f : 180.f) * scale_;
  const float gap = 14 * scale_;
  const float bandH = ImGui::GetContentRegionAvail().y;
  const float contentW = ImGui::GetContentRegionAvail().x - railW - gap;
  const bool rtl = lang == 1;
  // The rail sits on the reading start side: left in English, right in Arabic.
  if (!rtl) {
    drawRail(railW, bandH);
    ImGui::SameLine(0, gap);
  }
  // The content area itself is not a surface: every panel composes its own
  // cards, which is what makes the screens read as bento instead of one sheet.
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, rtl ? ImVec2(12 * scale_, 0) : ImVec2(0, 0));
  // A tab whose cards need more room than the window has must show that it
  // continues: a thin, quiet scrollbar instead of a card sliced off at the
  // window edge with nothing to say there is more. In Arabic that bar is drawn
  // on the reading side, so ImGui's own right-hand bar is turned off.
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, rtl ? 0.0f : 8 * scale_);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 4 * scale_);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(1, 1, 1, 0.10f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(1, 1, 1, 0.18f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(1, 1, 1, 0.24f));
  // The content child inherited the theme's card colour as its background,
  // which put a full-height sheet behind every tab; on Apps the two panes sat
  // on top of it and the empty half of the sheet read as a hole in the layout.
  // The page background belongs here, not a surface.
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::BeginChild("##content", ImVec2(contentW, bandH),
                    rtl ? ImGuiChildFlags_AlwaysUseWindowPadding : ImGuiChildFlags_None);
  // CI only: a page taller than the window has a lower half that no screenshot
  // has ever shown. The tour asks for one frame scrolled down so that half can
  // be looked at instead of assumed.
  // Set until it sticks: on the first frame of a page the scroll range is still
  // zero, so a single SetScrollY is clamped away and the shot shows the top.
  if (st_->scrollDemo > 0) {
    const float want = (float)st_->scrollDemo * scale_;
    if (ImGui::GetScrollY() < want - 1.f) ImGui::SetScrollY(want);
  }
  ImGui::PopStyleVar(3);
  switch (tab_) {
    case 0: drawApps(); break;
    case 1: drawGame(); break;
    case 2: drawPing(); break;
    case 3: drawDoctor(); break;
    case 4: drawVoiceFix(); break;
    case 5: drawVpn(); break;
    case 6: drawSettings(); break;
    case 7: drawFeatures(); break;
    case 8: drawAbout(); break;
    case 9: drawLimits(); break;
    case 10: drawHistory(); break;
    case 11: drawSpeedTest(); break;
    default: drawApps(); break;
  }
  // A little air under the last card so a scrolled tab does not end flush
  // against the window edge.
  ImGui::Dummy(ImVec2(0, 16 * scale_));
  if (rtl) DrawReadingScrollbar(scale_);
  ImGui::EndChild();
  ImGui::PopStyleColor(4);
  ImGui::PopStyleColor(1);
  if (rtl) {
    ImGui::SameLine(0, gap);
    drawRail(railW, bandH);
  }
  // First run: one card over the app that says what FlowLock needs and gives
  // two ways forward, instead of dropping a new user on a table of processes.
  if ((st_->firstRun || st_->bannerDemo == 5) && !firstRunClosed_) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(0, 0, 0, 150));
    const float cw = 520 * scale_;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (vp->Size.x - cw) * 0.5f,
                                   vp->Pos.y + (vp->Size.y - 300 * scale_) * 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(cw, 0), ImVec2(cw, FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12 * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24 * scale_, 22 * scale_));
    // Opaque: the mixed colour carried the card's own alpha, so the page behind
    // the welcome card showed through its own body text.
    ImVec4 frBg = Mix(t.card, t.bg, 0.25f);
    frBg.w = 1.0f;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, frBg);
    ImGui::Begin("##firstrun", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    SetSize(20.f / 15.f);
    ImGui::PushStyleColor(ImGuiCol_Text, t.text);
    Txt(Tr("fr_title", lang));
    ImGui::PopStyleColor();
    SetSize(1.0f);
    ImGui::Dummy(ImVec2(0, 8 * scale_));
    TxtBody(Tr("fr_body", lang));
    ImGui::Dummy(ImVec2(0, 10 * scale_));
    const char* bullets[3] = {Tr("fr_b1", lang), Tr("fr_b2", lang), Tr("fr_b3", lang)};
    for (int i = 0; i < 3; i++) {
      ImVec2 bp = ImGui::GetCursorScreenPos();
      ImDrawList* bdl = ImGui::GetWindowDrawList();
      const float dotX = gRtl ? (bp.x + ImGui::GetContentRegionAvail().x - 3 * scale_) : (bp.x + 3 * scale_);
      bdl->AddCircleFilled(ImVec2(dotX, bp.y + ImGui::GetTextLineHeight() * 0.5f), 3 * scale_,
                           ImGui::ColorConvertFloat4ToU32(t.accent));
      ImGui::Indent(14 * scale_);
      SetSize(12.f / 15.f);
      ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.dim, t.text, 0.4f));
      TxtWrap(bullets[i]);
      ImGui::PopStyleColor();
      SetSize(1.0f);
      ImGui::Unindent(14 * scale_);
      ImGui::Dummy(ImVec2(0, 6 * scale_));
    }
    ImGui::Dummy(ImVec2(0, 10 * scale_));
    // Both buttons through the one row helper: measured at their own sizes,
    // placed in reading order (primary at the right in Arabic), and stacked if
    // the card is too narrow for the pair.
    const std::string frSetup = Lbl("fr_setup", lang, "frsetup");
    const std::string frLater = Lbl("fr_later", lang, "frlater");
    const char* frLabels[2] = {frSetup.c_str(), frLater.c_str()};
    const int frHit = ButtonRow(frLabels, 2, 10 * scale_);
    if (frHit == 0) {
      tab_ = 6;
      firstRunClosed_ = true;
      st_->firstRun = false;
    } else if (frHit == 1) {
      firstRunClosed_ = true;
      st_->firstRun = false;
    }
    ImGui::End();
  }
  ImGui::End();
}

void UiRuntime::drawRail(float w, float h) {
  int lang = 0, theme = 0;
  {
    std::lock_guard<std::mutex> lk(st_->cfg->m);
    lang = st_->cfg->lang;
    theme = st_->cfg->theme;
  }
  const Theme& t = GetTheme(theme);
  const bool rtl = lang == 1;
  // A rail narrower than its label column carries icons only, and its rows get
  // shorter so all eleven pages still fit the height of a small window.
  const bool iconOnly = w < 100 * scale_;
  // Thirteen pages do not fit a short window at the full row height, and a rail
  // that loses its last item is worse than one with shorter rows: the height is
  // measured before anything is drawn and the rows give way when they must.
  float itemH = iconOnly ? 20.f : 40.f;
  if (!iconOnly) {
    const int items = 13;  // ten live pages, the update row, Settings and About
    const float pad = 18 * scale_ * 2;
    const float spacing = 3 * scale_;
    const float needed = (float)items * itemH * scale_ + (float)(items - 1) * spacing + pad;
    if (needed > h && h > 1.f) {
      itemH = std::max(24.f, (h - pad - (float)(items - 1) * spacing) / ((float)items * scale_));
    }
  }
  // Two working tiers under a labelled rule, then the system pages pinned to
  // the bottom of the rail. The rule is what makes the split read as structure
  // instead of the accidental hole it was before.
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * scale_, 18 * scale_));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 3 * scale_));
  ImGui::BeginChild("##rail", ImVec2(w, h), ImGuiChildFlags_None);
  static const struct { const char* key; int tab; int icon; } kLive[] = {
      {"apps", 0, IcApps},      {"game", 1, IcGame},   {"ping", 2, IcPing},
      {"limits", 9, IcLimits},  {"speedtest", 11, IcSpeed}, {"history", 10, IcHistory},
      {"doctor", 3, IcDoctor},  {"voicefix_short", 4, IcVoice}, {"vpn", 5, IcVpn},
      {"features", 7, IcFeatures}};
  static const struct { const char* key; int tab; int icon; } kSystem[] = {
      {"settings", 6, IcSettings}, {"about", 8, IcAbout}};
  for (const auto& it : kLive) {
    if (RailItem(Tr(it.key, lang), it.key, tab_ == it.tab, t, scale_, rtl, itemH, false, it.icon, iconOnly))
      tab_ = it.tab;
  }
  // Settings and About are anchored to the bottom edge. The mock has no rule
  // between the groups: the empty stretch is the separation, so it has to be a
  // stretch, not a gap of a few pixels.
  {
    const float need = itemH * scale_ * 3 + 3 * scale_ * 2;
    const float spacer = ImGui::GetContentRegionAvail().y - need;
    if (spacer > 0) ImGui::Dummy(ImVec2(0, spacer));
  }
  // The update control lives here for good: its own row above Settings, always
  // in the same place, with a quiet green pulse when a newer build is waiting.
  // The brief put it here and kept the status bar out of it, so nothing above
  // the rail is touched.
  {
    const updater::Ui u = updater::GetUi();
    const bool ready = u.phase == updater::Phase::Ready || st_->updDemo == 1;
    if (RailItem(Tr("update", lang), "update", false, t, scale_, rtl, itemH, false, IcUpdate, iconOnly,
                 ready ? 1 : 0))
      tab_ = 6;
  }
  for (const auto& it : kSystem) {
    if (RailItem(Tr(it.key, lang), it.key, tab_ == it.tab, t, scale_, rtl, itemH, false, it.icon, iconOnly))
      tab_ = it.tab;
  }
  ImGui::EndChild();
  ImGui::PopStyleVar(2);
}

void UiRuntime::drawTopBar() {
  int lang;
  int theme;
  {
    std::lock_guard<std::mutex> lk(st_->cfg->m);
    lang = st_->cfg->lang;
    theme = st_->cfg->theme;
  }
  const Theme& t = GetTheme(theme);
  const bool rtl = lang == 1;
  // status pill
  const char* msg;
  ImVec4 col = Mix(t.card, t.good, 0.25f);
  if (st_->driverOff) { msg = Tr("drv_off", lang); col = Mix(t.card, t.accent2, 0.3f); }
  else if (st_->lightMode && st_->engineOk) { msg = Tr("light_on", lang); col = Mix(t.card, t.accent2, 0.3f); }
  else if (st_->eng->remote() && !st_->eng->connected()) {
    // The service owns the engine and the pipe is gone: what is on screen is the
    // last thing it said, so say that instead of showing a green Ready over
    // numbers that stopped moving.
    msg = Tr("svc_lost", lang);
    col = Mix(t.card, t.danger, 0.35f);
  }
  else if (!st_->engineOk) { msg = Tr("engine_off", lang); col = Mix(t.card, t.danger, 0.35f); }
  else if (st_->eng->panic()) { msg = Tr("panic_on", lang); col = Mix(t.card, t.danger, 0.35f); }
  else if (st_->eng->engaged()) { msg = Tr("game_on", lang); col = Mix(t.card, t.good, 0.35f); }
  else if (!st_->eng->detectedGame().empty()) { msg = Tr("game_detected", lang); col = Mix(t.card, t.accent, 0.3f); }
  else if (st_->eng->pingGuardActive()) { msg = Tr("ping_on", lang); col = Mix(t.card, t.accent2, 0.3f); }
  else msg = Tr("protected", lang);
  // Choke on: the bar says so in the same pill that says what the app is doing,
  // in the danger tint. A mode that only shows on the page it lives on is one he
  // can forget he left on, and this one cuts programs off.
  std::string chokeMsg;
  if (st_->eng->chokeOn()) {
    chokeMsg = std::string(Tr("choke_word", lang)) + "  ·  " + msg;
    msg = chokeMsg.c_str();
    col = Mix(t.card, t.danger, 0.35f);
  }
  // Command bar: state and the two live counters group at the reading start,
  // one quiet action sits at the far end. In Arabic the whole order flips.
  // With the service gone these counters are the last thing it said. A frozen
  // number must never read as a live one, so the pills show a dash instead.
  const bool staleSvc = st_->eng->remote() && !st_->eng->connected();
  char db[48], ub[48];
  std::snprintf(db, sizeof db, "%s  %s", Tr("down", lang),
                staleSvc ? "-" : Rate(st_->eng->totalDownBps()).c_str());
  std::snprintf(ub, sizeof ub, "%s  %s", Tr("up", lang),
                staleSvc ? "-" : Rate(st_->eng->totalUpBps()).c_str());
  const float s = ImGui::GetFontSize() / 14.f;
  const float availW = ImGui::GetContentRegionAvail().x;
  const float padX = ImGui::GetStyle().WindowPadding.x;
  const float rowY = ImGui::GetCursorPosY();
  const char* gm = Tr("game", lang);
  SetSize(1.0f);
  const float gmW = ImGui::CalcTextSize(gm).x + 32 * s;
  SetSize(1.0f);
  const float pillW = ImGui::CalcTextSize(msg).x + 28 * s;
  const float dW = ImGui::CalcTextSize(db).x + 28 * s;
  const float uW = ImGui::CalcTextSize(ub).x + 28 * s;
  // The mock groups every pill at the reading start of the bar and leaves one
  // element at the far end, so the state, download and upload sit together.
  const float gapP = 8 * s;
  // On a narrow bar the counters go before they can be drawn over each other:
  // upload first, then download, then the shortcut. The state pill always
  // stays - it is the one thing on the bar that says what FlowLock is doing.
  const bool showUp = pillW + gapP + dW + gapP + uW + gapP + gmW <= availW;
  const bool showDn = pillW + gapP + dW + gapP + gmW <= availW;
  const bool showGm = pillW + gapP + gmW <= availW;
  float stX, dnX = 0.f, upX = 0.f, wmX = 0.f;
  if (rtl) {
    stX = availW - pillW;
    float x = stX - gapP;
    if (showDn) { dnX = x - dW; x = dnX - gapP; }
    if (showUp) { upX = x - uW; x = upX - gapP; }
  } else {
    stX = 0.0f;
    float x = stX + pillW + gapP;
    if (showDn) { dnX = x; x = dnX + dW + gapP; }
    if (showUp) { upX = x; x = upX + uW + gapP; }
    wmX = availW - gmW;
  }
  enum Slot { kGhost, kState, kDown, kUp };
  Slot order[4];
  float pos[4];
  int n = 0;
  order[n] = kState; pos[n++] = stX;
  if (showDn) { order[n] = kDown; pos[n++] = dnX; }
  if (showUp) { order[n] = kUp; pos[n++] = upX; }
  if (showGm) { order[n] = kGhost; pos[n++] = wmX; }
  // Draw left to right whatever the language: SameLine wants ascending x.
  for (int i = 0; i < n; i++)
    for (int j = i + 1; j < n; j++)
      if (pos[j] < pos[i]) {
        float tp = pos[i]; pos[i] = pos[j]; pos[j] = tp;
        Slot ts = order[i]; order[i] = order[j]; order[j] = ts;
      }
  for (int i = 0; i < n; i++) {
    float x = pos[i];
    // SameLine's offset is measured from the window edge, SetCursorPos from the
    // content region, so mixing them pulled every pill after the first one left
    // by the window padding: the state pill and the download pill ended up
    // touching while upload kept its 8px. Position them all the same way.
    ImGui::SetCursorPos(ImVec2(padX + x, rowY));
    if (order[i] == kGhost) {
      // The mock puts one quiet action at the far end of the bar: a shortcut
      // into the Game mode view, which owns every control that changes state.
      if (GhostPill(gm, t)) tab_ = 1;
    } else if (order[i] == kState) {
      Pill(msg, col, t.text);
    } else if (order[i] == kDown) {
      Pill(db, Mix(t.card, t.accent, 0.22f), t.text);
    } else {
      Pill(ub, Mix(t.card, t.accent2, 0.22f), t.text);
    }
  }
  ImGui::Dummy(ImVec2(0, 10 * scale_));
}

void UiRuntime::drawPingChart(const Theme& t, float w, float h, float threshold) {
  std::vector<float> hist = st_->eng->pingHistory();
  if (w < 10 * scale_ || h < 10 * scale_) return;
  // A plot with nothing in it is not a plot. The old code drew the trigger
  // dashes and a red tick per lost probe even with no samples at all, which is
  // what read as a broken graphic rather than "nothing measured yet".
  bool anyValid = false;
  for (float v : hist)
    if (v > 0) { anyValid = true; break; }
  if (!anyValid) {
    // A resting instrument, not an empty box: two faint reference lines, a
    // horizon at 70% with the waiting pill sitting on it, and a soft fill under
    // it. The 180px void with one floating pill read as a broken graphic.
    int lang0 = 0;
    {
      std::lock_guard<std::mutex> lk(st_->cfg->m);
      lang0 = st_->cfg->lang;
    }
    const char* lab = Tr("chart_waiting", lang0);
    ImVec2 cp = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float horizon = cp.y + h * 0.70f;
    // Under the horizon the wash fades out instead of stopping at a hard edge:
    // a flat 3% rectangle read as a stray box dropped into the plot.
    const ImU32 washTop =
        ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.055f));
    const ImU32 washBot = ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.0f));
    dl->AddRectFilledMultiColor(ImVec2(cp.x, horizon), ImVec2(cp.x + w, cp.y + h), washTop, washTop, washBot,
                                washBot);
    // Gridlines at 9/255 disappeared into the card, so the empty plot read as a
    // blank panel rather than a resting instrument.
    dl->AddLine(ImVec2(cp.x, cp.y + h * 0.35f), ImVec2(cp.x + w, cp.y + h * 0.35f),
                IM_COL32(255, 255, 255, 20), 1.0f);
    dl->AddLine(ImVec2(cp.x, cp.y + h * 0.70f), ImVec2(cp.x + w, cp.y + h * 0.70f),
                IM_COL32(255, 255, 255, 20), 1.0f);
    for (float x = cp.x; x < cp.x + w; x += 10 * scale_)
      dl->AddLine(ImVec2(x, horizon), ImVec2(std::min(x + 4 * scale_, cp.x + w), horizon),
                  IM_COL32(255, 255, 255, 30), 1.0f);
    SetSize(12.f / 15.f);
    const float tw = ImGui::CalcTextSize(lab).x;
    const float ph = 26 * scale_, pw = tw + 22 * scale_;
    const float cx = cp.x + (w - pw) * 0.5f, cy = horizon - ph * 0.5f;
    dl->AddRectFilled(ImVec2(cx, cy), ImVec2(cx + pw, cy + ph),
                      ImGui::ColorConvertFloat4ToU32(Mix(t.card, t.dim, 0.10f)), ph * 0.5f);
    dl->AddRect(ImVec2(cx, cy), ImVec2(cx + pw, cy + ph),
                ImGui::ColorConvertFloat4ToU32(Mix(t.card, t.dim, 0.22f)), ph * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(cx + 11 * scale_, cy + (ph - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.dim, t.bg, 0.1f));
    ImGui::TextUnformatted(lab);
    ImGui::PopStyleColor();
    SetSize(1.0f);
    ImGui::SetCursorScreenPos(cp);
    ImGui::Dummy(ImVec2(w, h));
    return;
  }
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec4 line = Mix(t.accent, ImVec4(1, 1, 1, 1), 0.35f);
  const ImU32 lineC = ImGui::ColorConvertFloat4ToU32(line);
  const ImU32 topFill = ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.16f));
  const ImU32 midFill = ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.04f));
  const ImU32 dimc = ImGui::ColorConvertFloat4ToU32(ImVec4(t.dim.x, t.dim.y, t.dim.z, 0.5f));
  const ImU32 sand = ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent2.x, t.accent2.y, t.accent2.z, 0.55f));
  const ImU32 band = ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent2.x, t.accent2.y, t.accent2.z, 0.07f));
  // A lost probe is an event on the timeline, not a hole in the geometry: a
  // translucent crimson column and a crimson stretch of line where the reading
  // was held across the gap.
  const ImU32 lossBand = ImGui::ColorConvertFloat4ToU32(ImVec4(t.danger.x, t.danger.y, t.danger.z, 0.10f));
  const ImU32 lossLine = ImGui::ColorConvertFloat4ToU32(ImVec4(t.danger.x, t.danger.y, t.danger.z, 0.60f));
  const ImU32 lossDot = ImGui::ColorConvertFloat4ToU32(ImVec4(t.danger.x, t.danger.y, t.danger.z, 0.85f));
  // A narrow plot cannot show 180 samples honestly: two samples land on the
  // same pixel column and one of them disappears. Pooling pairs by their max
  // keeps the spike and halves the count, so the shape survives the width.
  if (hist.size() > (size_t)(w / 2.0f)) {
    std::vector<float> pooled;
    pooled.reserve(hist.size() / 2 + 1);
    for (size_t i = 0; i + 1 < hist.size(); i += 2) {
      const float a = hist[i], b = hist[i + 1];
      pooled.push_back(a > 0 && b > 0 ? std::max(a, b) : (a > 0 ? a : b));
    }
    if (hist.size() % 2) pooled.push_back(hist.back());
    hist.swap(pooled);
  }
  const float base = (float)st_->eng->pingBaseline();
  const float trigger = base + threshold;
  // The y axis has to hold the trigger line and the real jitter without letting
  // one 900ms timeout squash a 30ms line into a flat 2px strip.
  std::vector<float> vals;
  vals.reserve(hist.size());
  for (float v : hist)
    if (v > 0) vals.push_back(v);
  std::sort(vals.begin(), vals.end());
  const float p95 = vals[(size_t)std::min<size_t>(vals.size() - 1, (size_t)((float)vals.size() * 0.95f))];
  float mx = std::max(std::max(60.f, trigger * 1.45f), p95 * 1.25f);
  mx = std::ceil(mx / 10.f) * 10.f;
  const float top = 4 * scale_, bot = h - 4 * scale_;
  auto yOf = [&](float v) { return p.y + bot - (std::min(v, mx) / mx) * (bot - top); };
  auto xOf = [&](size_t i) {
    return p.x + (hist.size() > 1 ? (w * (float)i / (float)(hist.size() - 1)) : 0.f);
  };
  // Slow-window band: the stretches the reading sat above the trigger, which is
  // when the guard was clamping the background apps.
  {
    size_t runStart = 0;
    bool inRun = false;
    for (size_t i = 0; i < hist.size(); i++) {
      bool over = hist[i] > 0 && hist[i] >= trigger;
      if (over && !inRun) { inRun = true; runStart = i; }
      if (inRun && (!over || i + 1 == hist.size())) {
        size_t end = over ? i : (i ? i - 1 : 0);
        // From the trigger line up, not the full height of the plot: a
        // full-height block read as a stray rectangle dropped behind the line,
        // and several of them read as a broken chart. This shades the zone the
        // reading was above, which is what the band was always meant to say.
        const float yTrig = yOf(trigger);
        dl->AddRectFilled(ImVec2(xOf(runStart), p.y), ImVec2(xOf(end), yTrig), band);
        inRun = false;
      }
    }
  }
  // The line is continuous across a lost probe, in crimson, so the eye reads
  // one instrument that missed a beat instead of several disconnected pieces.
  float lastValid = -1;
  for (size_t i = 0; i < hist.size(); i++) {
    const float x = xOf(i);
    // The reading carried across a lost probe is always the one before it. A
    // segment that reached forward to the next good sample drew a flat line
    // backwards in time.
    const float carried = lastValid;
    if (hist[i] <= 0) {
      dl->AddRectFilled(ImVec2(x - 2 * scale_, p.y), ImVec2(x + 2 * scale_, p.y + h), lossBand);
      if (lastValid > 0) dl->AddCircleFilled(ImVec2(x, yOf(lastValid)), 1.6f * scale_, lossDot);
    } else {
      lastValid = hist[i];
    }
    if (i == 0) continue;
    const float prev = hist[i - 1] > 0 ? hist[i - 1] : carried;
    const float cur = hist[i] > 0 ? hist[i] : carried;
    if (prev <= 0 || cur <= 0) continue;
    const bool lost = hist[i] <= 0 || hist[i - 1] <= 0;
    const ImVec2 a(xOf(i - 1), yOf(prev)), b(x, yOf(cur));
    if (!lost) {
      const float midY = (a.y + b.y) * 0.5f;
      dl->AddQuadFilled(ImVec2(a.x, p.y + bot), ImVec2(b.x, p.y + bot), ImVec2(b.x, midY), ImVec2(a.x, midY),
                        midFill);
      dl->AddQuadFilled(ImVec2(a.x, midY), ImVec2(b.x, midY), b, a, topFill);
    }
    dl->AddLine(a, b, lost ? lossLine : lineC, 1.3f * scale_);
  }
  auto dash = [&](float y, ImU32 c, float on, float off) {
    if (y < p.y || y > p.y + h) return;
    for (float x = p.x; x < p.x + w; x += on + off)
      dl->AddLine(ImVec2(x, y), ImVec2(std::min(x + on, p.x + w), y), c, 1.0f);
  };
  float yBase = yOf(base), yTrig = yOf(trigger);
  // Two dashed reference lines a few pixels apart read as a printing error, so
  // they keep at least 22px between them whatever the threshold is set to.
  if (base > 0 && yBase - yTrig < 22 * scale_) yTrig = yBase - 22 * scale_;
  if (base > 0) dash(yBase, dimc, 5 * scale_, 6 * scale_);
  dash(yTrig, sand, 2 * scale_, 5 * scale_);
  ImGui::Dummy(ImVec2(w, h));
}

void UiRuntime::drawPingHero(const Theme& t, int lang, float w, float h, int threshold) {
  CardBegin("##pinghero", ImVec2(w, h), t, scale_);
  // Values taken from the mock: 15px heading, 11px window label, 42px reading
  // with a 13px unit, an 11.5px row of three figures, then the chart, then one
  // 12px sentence pinned to the bottom behind a hairline.
  const ImVec4 meta = Mix(t.dim, t.bg, 0.15f);
  const ImVec4 kvVal = t.text;
  // The hero number is the theme's own ink: the 28% white boost made it glare
  // against a near-black card, which is the opposite of the mock's quiet type.
  const ImVec4 bigCol = t.text;
  {
    const char* lab = Tr("last30", lang);
    SetSize(12.f / 15.f);
    const float tw = ImGui::CalcTextSize(lab).x;
    const float th = ImGui::GetTextLineHeight();
    SetSize(1.0f);
    HeaderRow(Tr("ping_now", lang), 14.f / 15.f, tw, th, 12 * scale_, Mix(t.text, t.dim, 0.25f), [&]() {
      SetSize(12.f / 15.f);
      ImGui::PushStyleColor(ImGuiCol_Text, meta);
      ImGui::TextUnformatted(lab);
      ImGui::PopStyleColor();
      SetSize(1.0f);
    });
  }
  ImGui::Dummy(ImVec2(0, 8 * scale_));
  const double ms = st_->eng->pingMs();
  // Whether a probe has come back yet decides the whole card: before the first
  // one the reading is a state, not a number.
  std::vector<float> heroHist = st_->eng->pingHistory();
  bool heroMeasured = false;
  for (float v : heroHist)
    if (v > 0) { heroMeasured = true; break; }
  const bool guardOn = st_->eng->pingGuardActive();
  char num[32];
  if (ms > 0) std::snprintf(num, sizeof num, "%.0f", ms);
  else std::snprintf(num, sizeof num, "%s", "--");
  const float heroTop = ImGui::GetCursorScreenPos().y;
  const float heroBox = 42 * scale_;
  if (!heroMeasured) {
    // Never "-- ms": a unit on a pair of dashes reads as a failed sensor. The
    // card says which state it is in, at 26px, inside the same 42px line box,
    // so the first number landing does not move anything under it.
    SetSize(26.f / 15.f);
    ImGui::PushStyleColor(ImGuiCol_Text, guardOn ? Mix(t.text, t.accent, 0.35f) : Mix(t.text, t.dim, 0.35f));
    Txt(guardOn ? Tr("ping_probing", lang) : Tr("ping_standby", lang));
    ImGui::PopStyleColor();
    SetSize(1.0f);
    const float after = ImGui::GetCursorScreenPos().y;
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, std::max(after, heroTop + heroBox)));
  } else {
    ImFont* big = heroFont_ ? heroFont_ : ImGui::GetFont();
    ImGui::PushFont(big);
    ImGui::PushStyleColor(ImGuiCol_Text, bigCol);
    Txt(num);
    ImGui::PopStyleColor();
    const float bigH = ImGui::GetItemRectSize().y;
    ImGui::PopFont();
    const float smallH = ImGui::GetTextLineHeight();
    // 5px put "ms" against the digits; the scale's smallest step is 8.
    ImGui::SameLine(0, 8 * scale_);
    // The unit sits on the number's baseline, not on its cap line. Moving the
    // cursor down inside the same line keeps it on that line; setting a screen
    // position above the line start made ImGui wrap it to the next one.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (bigH - smallH) - 2 * scale_);
    SetSize(1.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, meta);
    Txt("ms");
    ImGui::PopStyleColor();
    SetSize(1.0f);
    const float after = ImGui::GetCursorScreenPos().y;
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, std::max(after, heroTop + heroBox)));
  }
  // The three figures that explain the reading.
  ImGui::Dummy(ImVec2(0, 6 * scale_));
  SetSize(12.f / 15.f);
  {
    std::vector<float> hh = st_->eng->pingHistory();
    bool measured = false;
    for (float v : hh)
      if (v > 0) { measured = true; break; }
    char b1[32], b2[32], b3[32];
    if (measured) {
      std::snprintf(b1, sizeof b1, "%.0f", st_->eng->pingBaseline());
      std::snprintf(b2, sizeof b2, "%.1f%%", st_->eng->pingLossPct());
      std::snprintf(b3, sizeof b3, "%.0f ms", st_->eng->pingJitterMs());
    } else {
      // Nothing has been probed yet. "Normal 0 / Lost 100.0% / Jitter 0 ms" is
      // not a measurement, it is a missing one, and it read as a broken panel.
      std::snprintf(b1, sizeof b1, "%s", "--");
      std::snprintf(b2, sizeof b2, "%s", "--");
      std::snprintf(b3, sizeof b3, "%s", "--");
    }
    struct KV { const char* label; const char* value; ImVec4 col; };
    // Unmeasured dashes sit back in the card instead of carrying the same
    // weight as a live reading.
    const ImVec4 pendCol = Mix(t.dim, t.card, 0.25f);
    const ImVec4 vcol = measured ? kvVal : pendCol;
    KV kvs[3] = {{Tr("ping_base", lang), b1, vcol},
                 {Tr("doc_col_loss", lang), b2, vcol},
                 {Tr("doc_col_jit", lang), b3, vcol}};
    // The row is measured before it is drawn: in Arabic it starts at the right
    // edge and grows leftwards, and SameLine only ever grows rightwards, which
    // pushed the second and third figure off the card.
    float lw[3], vw[3];
    const float gapV = 8 * scale_, gapI = 20 * scale_;
    float total = 0;
    for (int i = 0; i < 3; i++) {
      lw[i] = ImGui::CalcTextSize(kvs[i].label).x;
      if (monoFont_) ImGui::PushFont(monoFont_);
      vw[i] = ImGui::CalcTextSize(kvs[i].value).x;
      if (monoFont_) ImGui::PopFont();
      total += lw[i] + gapV + vw[i] + (i ? gapI : 0);
    }
    const float rowY = ImGui::GetCursorPosY();
    const float startX = gRtl ? ImGui::GetWindowContentRegionMax().x - total : ImGui::GetCursorPosX();
    float x = startX;
    for (int i = 0; i < 3; i++) {
      ImGui::SetCursorPos(ImVec2(x, rowY));
      ImGui::PushStyleColor(ImGuiCol_Text, meta);
      ImGui::TextUnformatted(kvs[i].label);
      ImGui::PopStyleColor();
      ImGui::SameLine(x + lw[i] + gapV);
      if (monoFont_) ImGui::PushFont(monoFont_);
      ImGui::PushStyleColor(ImGuiCol_Text, kvs[i].col);
      ImGui::TextUnformatted(kvs[i].value);
      ImGui::PopStyleColor();
      if (monoFont_) ImGui::PopFont();
      x += lw[i] + gapV + vw[i] + gapI;
    }
    ImGui::SetCursorPos(ImVec2(startX, rowY + ImGui::GetTextLineHeight()));
  }
  SetSize(1.0f);
  ImGui::Dummy(ImVec2(0, 14 * scale_));
  // One sentence, and only when it is true, pinned to the bottom of the card.
  int gs = st_->eng->pingState();
  const char* line = Tr("ping_st_idle", lang);
  ImVec4 col = t.accent2;
  // Three different silences, told apart: the guard is off, the guard is on but
  // has no samples yet, or the guard is watching a measured line.
  if (!guardOn) {
    line = Tr("ping_st_off", lang);
    col = t.dim;
  } else if (!heroMeasured) {
    line = Tr("ping_st_warming", lang);
    col = t.accent2;
  } else if (gs == 1) {
    line = Tr("ping_st_clamp", lang);
  } else if (gs == 2) {
    line = Tr("ping_st_line", lang);
    col = t.danger;
  }
  // Measured at the face it is drawn in, which is the 15px body. It used to be
  // measured at the 12px caption and drawn at 15px, so the longer Arabic
  // sentence wrapped to one more line than was budgeted and the card cut its
  // last line off.
  SetSize(1.0f);
  const float wrapW = ImGui::GetContentRegionAvail().x;
  const float textH = ImGui::CalcTextSize(line, nullptr, false, wrapW).y;
  const float gapAbove = 13 * scale_;
  const float footerH = gapAbove + textH;
  // The sentence is measured first, then pinned to the card's own bottom edge.
  // Left to the item flow it ran a line past the card: every Dummy above it also
  // paid an item spacing the old budget never counted, so the second line of
  // "Ping Guard is off. Turn it on below to protect your latency." was clipped.
  const float innerBottom =
      ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y;
  const float chartTop = ImGui::GetCursorScreenPos().y;
  // The sentence owns the bottom of the card: when the card is too short for
  // both, the plot gives up height down to a sliver before the footer's last
  // line is ever clipped. A 60px floor here is what cut the second line of the
  // Arabic sentence, which is longer than the English one and wraps in a
  // narrower card. The 180px plot still wins whenever there is room for it.
  const float hairY = std::max(chartTop + 4 * scale_, innerBottom - footerH);
  // The plot is a fixed 180px instrument, per the design: the same height on
  // every screen and every window size, so two screenshots of the same tab are
  // comparable. A card too short for it is the only thing that shrinks it.
  const float chartH = std::min(180 * scale_, std::max(0.0f, hairY - chartTop - 4 * scale_));
  drawPingChart(t, wrapW, chartH, (float)threshold);
  {
    // Placed, not advanced: a Dummy here would add its own item spacing and
    // push the sentence back over the card's edge.
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, hairY));
    ImVec2 cp = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(cp.x, cp.y + 0.5f), ImVec2(cp.x + wrapW, cp.y + 0.5f), IM_COL32(255, 255, 255, 12),
                1.0f);
    ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + gapAbove));
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    TxtWrap(line);
    ImGui::PopStyleColor();
  }
  SetSize(1.0f);
  CardEnd();
}

// Per-app rate history for the traces: one short ring per process, sampled at
// the same cadence the app list refreshes at, so a trace is the app's own last
// minute and not a decoration.
struct TraceRing {
  float v[90] = {0};
  int n = 0, head = 0;
  double at = -1;
  void push(float x) {
    v[head] = x;
    head = (head + 1) % 90;
    if (n < 90) n++;
  }
};
std::map<std::string, TraceRing> g_traces;

// One beat of an ECG at unit height: the P wave, the QRS spike, then the T
// wave. `u` runs 0..1 across the beat.
float EcgShape(float u) {
  auto bump = [](float x, float c, float w) {
    const float d = (x - c) / w;
    return std::exp(-d * d);
  };
  float y = 0.0f;
  y += 0.18f * bump(u, 0.14f, 0.030f);
  y -= 1.00f * bump(u, 0.30f, 0.012f);
  y += 0.34f * bump(u, 0.335f, 0.014f);
  y += 0.26f * bump(u, 0.58f, 0.040f);
  return y;
}

// Draws one app's trace between two screen points. `v` is the rate as a
// fraction of the busiest app on screen; `flat` is a blocked app, whose line is
// dead at the baseline in the same colour.
// A rate arrow, drawn as geometry. The interface prints its numbers in the mono
// face, and in the real window that face is a system font whose coverage this
// build cannot know; a character the atlas does not carry comes out as a
// question mark. Three lines and a triangle cannot go missing.
void DrawRateArrow(ImDrawList* dl, ImVec2 c, float h, ImU32 col, bool up, float th) {
  const float half = h * 0.5f;
  const float headH = h * 0.40f, headW = h * 0.30f;
  if (up) {
    dl->AddLine(ImVec2(c.x, c.y + half), ImVec2(c.x, c.y - half + headH * 0.55f), col, th);
    dl->AddTriangleFilled(ImVec2(c.x, c.y - half), ImVec2(c.x - headW, c.y - half + headH),
                          ImVec2(c.x + headW, c.y - half + headH), col);
  } else {
    dl->AddLine(ImVec2(c.x, c.y - half), ImVec2(c.x, c.y + half - headH * 0.55f), col, th);
    dl->AddTriangleFilled(ImVec2(c.x, c.y + half), ImVec2(c.x - headW, c.y + half - headH),
                          ImVec2(c.x + headW, c.y + half - headH), col);
  }
}

ImVec2 GaugeFreeHead(bool rtl, ImVec2 p0, ImVec2 p1, float base, float amp, float live) {
  const float x = rtl ? p0.x : p1.x;
  return ImVec2(x, base - amp * live);
}
void DrawTrace(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float v, double t, ImU32 col, bool flat, float th,
               bool rtl) {
  const float w = p1.x - p0.x, h = p1.y - p0.y;
  if (w < 8 || h < 8) return;
  const float base = p0.y + h * 0.62f;
  const float amp = h * 0.42f * (0.18f + 0.82f * std::clamp(v, 0.0f, 1.0f));
  const int steps = (int)std::max(24.0f, w / 1.6f);
  ImVec2 prev;
  bool have = false;
  for (int i = 0; i <= steps; i++) {
    const float f = (float)i / steps;
    const float x = rtl ? (p1.x - w * f) : (p0.x + f * w);
    float y = base;
    if (flat) {
      y = base + std::sin(f * 60.0f) * 0.4f;
    } else {
      const float beats = 2.4f;
      const float u = f * beats + (float)t * 0.55f;
      const float ph = u - std::floor(u);
      y = base + EcgShape(ph) * amp;
      y += std::sin(f * 40.0f + (float)t * 3.0f) * 0.6f;
    }
    const ImVec2 cur(x, y);
    if (have) dl->AddLine(prev, cur, col, th);
    prev = cur;
    have = true;
  }
}

// The same trace, drawn from the app's own history instead of a beat that runs
// whether or not anything is moving. The height comes from that app's own
// busiest sample in the window, so an app pulling a lot pulses across the row
// and an app pulling a little keeps to its own scale. An app registered on the
// network and pulling nothing draws a flat line: there is no motion to show,
// and inventing one would be the opposite of what the line is for.
void DrawTraceHistory(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const TraceRing& ring, ImU32 col, bool blocked,
                      float th, bool rtl, float nowBps, float busiestBps) {
  const float w = p1.x - p0.x, h = p1.y - p0.y;
  if (w < 8 || h < 8) return;
  const float base = p0.y + h * 0.80f;
  float peak = 0.f;
  for (int i = 0; i < ring.n; i++) peak = std::max(peak, ring.v[i]);
  // How tall this app's line is allowed to be: its own shape, scaled by how much
  // it pulls next to the busiest app on screen. A heavy app pulses across the
  // row, a light one keeps its own shape at a third of the height instead of
  // vanishing, and one pulling nothing is a flat line below.
  const float share = busiestBps > 1.f ? std::clamp(peak / busiestBps, 0.f, 1.f) : 1.f;
  const float amp = h * 0.66f * (0.34f + 0.66f * std::sqrt(share));
  // 4 KB/s is the floor the height is measured against: below it a trickle must
  // not be drawn as if it were the whole line, and above it the app's own peak
  // sets the scale.
  const float scale = std::max(peak, 4096.f);
  const int n = ring.n;
  if (blocked || n < 2 || peak <= 1.f) {
    const ImVec2 a(p0.x, base), b(p1.x, base);
    dl->AddLine(a, b, col, th);
    return;
  }
  // Straight runs only. The line used to be interpolated across two dozen
  // points, which drew a wave; he wants a line that steps. Each sample holds
  // its height for its own slot, the line jumps to the next height, and there
  // is no blend anywhere, so the shape is a staircase that moves as traffic
  // arrives and never a curve.
  auto sampleAt = [&](int idx) {
    const int ringIdx = (ring.head - n + idx + 90 * 2) % 90;
    return ring.v[ringIdx];
  };
  // Wide slots, so each run is a visible straight line rather than a wobble:
  // one slot per thirteen logical pixels (th is the stroke width, 1.6 px at
  // scale 1), and never more slots than there are samples.
  const int steps = std::clamp((int)(w / (13.f * std::max(0.5f, th / 1.6f))), 6, n);
  float prevY = 0.f;
  bool have = false;
  for (int i = 0; i < steps; i++) {
    // The newest sample in this slice sets the height for the whole run.
    const int idx = std::min(n - 1, (int)std::lround(((double)i + 1.0) * (double)n / (double)steps) - 1);
    const float val = sampleAt(std::max(0, idx));
    const float t01 = std::clamp(val / scale, 0.f, 1.f);
    const float y = base - amp * t01;
    const float f0 = (float)i / steps, f1 = (float)(i + 1) / steps;
    const float xa = rtl ? (p1.x - w * f0) : (p0.x + w * f0);
    const float xb = rtl ? (p1.x - w * f1) : (p0.x + w * f1);
    dl->AddLine(ImVec2(xa, y), ImVec2(xb, y), col, th);
    if (have) dl->AddLine(ImVec2(xa, prevY), ImVec2(xa, y), col, th);
    prevY = y;
    have = true;
  }
  // A soft head on the newest sample, its strength from the live rate: the line
  // reads as moving because the data moves, not because a clock moves it.
  const float live = std::clamp(nowBps / scale, 0.f, 1.f);
  if (live > 0.02f) {
    // The head sits on the newest run, where the line actually is, not on a
    // point of its own.
    const ImVec2 head(rtl ? p0.x : p1.x, prevY);
    ImVec4 c4 = ImGui::ColorConvertU32ToFloat4(col);
    c4.w = 0.20f + 0.55f * live;
    dl->AddCircleFilled(head, std::max(2.f, th * 1.6f), ImGui::ColorConvertFloat4ToU32(c4));
  }
}

// The two totals at the top of the Apps screen: one moving area per direction,
// the reading in the corner and the minute's low, average and peak under it.
struct TotalRing {
  float v[120] = {0};
  int n = 0, head = 0;
  double at = -1;
  void push(float x) {
    v[head] = x;
    head = (head + 1) % 120;
    if (n < 120) n++;
  }
};
TotalRing g_totalDown, g_totalUp;

void TotalCard(const char* id, float w, float h, bool down, const Theme& t, float scale, int lang,
               double bps, double nowT) {
  TotalRing& ring = down ? g_totalDown : g_totalUp;
  if (nowT - ring.at > 0.25) {
    ring.push((float)bps);
    ring.at = nowT;
  }
  CardBegin(id, ImVec2(w, h), t, scale);
  const ImVec4 accent = down ? t.accent : t.accent2;
  CardTitle(Tr(down ? "total_down" : "total_up", lang), nullptr, t, scale);
  ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, accent, 0.2f));
  SetSize(1.75f);
  Txt(Rate(bps).c_str());
  SetSize(1.0f);
  ImGui::PopStyleColor();
  {
    float mn = 1e9f, mx = 0.f;
    double sum = 0;
    int n = 0;
    for (int i = 0; i < ring.n; i++) {
      const float v = ring.v[(ring.head - 1 - i + 240) % 120];
      mn = std::min(mn, v);
      mx = std::max(mx, v);
      sum += v;
      n++;
    }
    if (!n) mn = 0.f;
    char b[160];
    std::snprintf(b, sizeof b, "%s %s   %s %s   %s %s", Tr("min", lang), Rate(mn).c_str(), Tr("avg", lang),
                  Rate(n ? sum / n : 0).c_str(), Tr("max", lang), Rate(mx).c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.55f));
    SetSize(12.5f / 15.f);
    Txt(b);
    SetSize(1.0f);
    ImGui::PopStyleColor();
  }
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float pw = ImGui::GetContentRegionAvail().x;
    // The chart gets what the card has left and no more: it used to claim a
    // 48px minimum, which on a short card drew it past the rounded bottom edge.
    const float ph =
        std::min(ImGui::GetContentRegionAvail().y - ImGui::GetStyle().ItemSpacing.y - 2 * scale, 200 * scale);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ph < 24 * scale) {  // no room for a chart: the numbers are the card
      CardEnd();
      return;
    }
    float peak = 1024.0f;
    for (int i = 0; i < ring.n; i++) peak = std::max(peak, ring.v[i]);
    peak *= 1.12f;
    // Thirty slots of four samples each, so every run is a visible straight
    // line. The drawing that follows steps between them; nothing here is
    // smoothed or interpolated.
    const int N = 30;
    std::vector<ImVec2> pts;
    pts.reserve(N);
    // The part of the minute that has not happened yet is drawn as the current
    // rate rather than as zero: a chart that starts at the floor and jumps in
    // the last second reads as a fault, not as a fresh reading.
    const float latest = ring.n ? ring.v[(ring.head - 1 + 120) % 120] : (float)bps;
    for (int i = 0; i < N; i++) {
      // The last sample of the pair is the height for that slot: the newest
      // reading wins, and the line holds it flat until the next one.
      const int last = std::min(119, i * 4 + 3);
      const int idx = (ring.head - 120 + last + 240) % 120;
      const float v = ((N - ring.n / 4) > i) ? latest : ring.v[idx];
      const float x = p.x + pw * (float)i / (float)(N - 1);
      const float y = p.y + ph - (v / peak) * (ph - 6 * scale);
      pts.push_back(ImVec2(x, y));
    }
    ImVec4 fill = accent;
    fill.w = IsLight(t) ? 0.14f : 0.10f;
    const ImU32 fillU = ImGui::ColorConvertFloat4ToU32(fill);
    const ImU32 lineU = ImGui::ColorConvertFloat4ToU32(accent);
    // Each slot is a flat run at its own height with a square step down to the
    // next one: a straight line that moves, never a drawn curve.
    for (int i = 0; i + 1 < (int)pts.size(); i++) {
      dl->AddRectFilled(ImVec2(pts[i].x, pts[i].y), ImVec2(pts[i + 1].x, p.y + ph), fillU);
      dl->AddLine(ImVec2(pts[i].x, pts[i].y), ImVec2(pts[i + 1].x, pts[i].y), lineU, 1.8f * scale);
      if (i + 2 < (int)pts.size())
        dl->AddLine(ImVec2(pts[i + 1].x, pts[i].y), ImVec2(pts[i + 1].x, pts[i + 1].y), lineU, 1.8f * scale);
    }
    ImGui::Dummy(ImVec2(pw, ph));
  }
  CardEnd();
}

void UiRuntime::drawAppsTable(const Theme& t, int lang, bool showAll, float w, float h, float rowH) {
  Config& cfg = *st_->cfg;
  CardBegin("##appscard", ImVec2(w, h), t, scale_, true);
  if (st_->lightMode && st_->engineOk) {
    TxtBody(Tr("light_note", lang));
  } else if (st_->driverOff) {
    TxtBody(Tr("drv_off_note", lang));
    CardEnd();
    return;
  }
  // Heading at the reading start, the show-all control at the reading end, both
  // measured at their own sizes before either is placed. The old row measured
  // the checkbox and then never used the width, so a long Arabic label could
  // still reach the title on a narrow card.
  const ImVec4 meta = Mix(t.dim, t.bg, 0.15f);
  bool sa = showAll;
  const char* lab = Tr("show_all", lang);
  float cbW = 0.f, cbH = 0.f;
  {
    SetSize(12.f / 15.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3 * scale_, 2 * scale_));
    cbH = ImGui::GetFrameHeight();
    cbW = cbH + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(lab).x;
    ImGui::PopStyleVar();
    SetSize(1.0f);
  }
  HeaderRow(Tr("apps", lang), 20.f / 15.f, cbW, cbH, 14 * scale_, t.text, [&]() {
    SetSize(12.f / 15.f);
    ImGui::PushStyleColor(ImGuiCol_Text, meta);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, t.accent);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3 * scale_, 2 * scale_));
    bool toggled = ImGui::Checkbox(lab, &sa);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    SetSize(1.0f);
    if (toggled) {
      std::lock_guard<std::mutex> lk(cfg.m);
      cfg.showAll = sa;
      cfg.dirty = true;
    }
  });
  ImGui::Dummy(ImVec2(0, 6 * scale_));
  if (rows_.empty()) {
    EmptyState(Tr("em_apps_t", lang), Tr("em_apps_b", lang), t, scale_);
    CardEnd();
    return;
  }
  // ---- the live traces ---------------------------------------------------
  // One trace per running app, drawn as a heartbeat: a quiet baseline with a
  // spike whose height follows the rate, so a busy app reads as a fast, tall
  // pulse and an idle one as a nearly flat line. A blocked app flatlines.
  const float room2 = ImGui::GetContentRegionAvail().y - 2 * scale_;
  int visible = 0;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    for (auto& r : rows_) {
      const bool ess = IsEssentialName(r.name);
      const bool hr = cfg.rules.find(r.name) != cfg.rules.end();
      if (ess && !showAll && !r.isGame && r.name != "discord.exe" && !hr && !r.blocked && !r.throttled)
        continue;
      visible++;
    }
  }
  // One row height, and the card scrolls when the list is longer than it: a
  // row that is silently dropped is worse than one that is a scroll away.
  const float rowH2 = std::clamp(room2 / std::max(1, visible), 46 * scale_, 64 * scale_);
  const int fit = std::max(1, (int)std::floor(room2 / rowH2));
  (void)fit;
  double mx = 100 * 1024;
  for (auto& r : rows_) mx = std::max(mx, std::max(r.downBps, r.upBps));
  const bool stale = st_->eng->remote() && !st_->eng->connected();
  const bool rtl = lang == 1;
  const double nowT = ImGui::GetTime();
  int drawn = 0;
  for (auto& r : rows_) {
    Rule rule;
    bool hasRule = false;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      auto it = cfg.rules.find(r.name);
      if (it != cfg.rules.end()) { rule = it->second; hasRule = true; }
    }
    const bool essential = IsEssentialName(r.name);
    if (essential && !showAll && !r.isGame && r.name != "discord.exe" && !hasRule && !r.blocked &&
        !r.throttled)
      continue;
    drawn++;

    TraceRing& ring = g_traces[r.name];
    if (nowT - ring.at > 0.25) {
      // Raw bytes per second, not a share of the busiest app on screen: the
      // row's height is scaled to this app's own traffic when it is drawn.
      ring.push((float)std::max(r.downBps, r.upBps));
      ring.at = nowT;
    }

    ImGui::PushID(r.name.c_str());
    const ImVec2 rp = ImGui::GetCursorScreenPos();
    const float rowW = ImGui::GetContentRegionAvail().x;
    // This button covers the whole row and exists to catch the hover wash, but
    // the limits and the block switch are submitted after it and sit inside it.
    // Without AllowOverlap the row button holds HoveredId and ActiveId, and
    // ImGui refuses hover to every later item that overlaps an active one, so
    // the switch was dead to the mouse: the click never reached it.
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##row", ImVec2(rowW, rowH2));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Tok k = Tokens(t);
    // Hover is a wash that fades in over a few frames, never a hard block.
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID gid = ImGui::GetItemID();
    const float target = hov ? 1.0f : 0.0f;
    float ha = store->GetFloat(gid, target);
    ha += (target - ha) * 0.20f;
    if (std::fabs(target - ha) < 0.01f) ha = target;
    store->SetFloat(gid, ha);
    if (ha > 0.01f) {
      ImVec4 fill = k.hot;
      fill.w *= ha;
      dl->AddRectFilled(rp, ImVec2(rp.x + rowW, rp.y + rowH2), ImGui::ColorConvertFloat4ToU32(fill),
                        12 * scale_);
    }
    dl->AddLine(ImVec2(rp.x, rp.y + rowH2), ImVec2(rp.x + rowW, rp.y + rowH2),
                ImGui::ColorConvertFloat4ToU32(k.line), 1.0f);

    const float pad = 10 * scale_;
    // Each app carries its own icon at the reading edge, one size for every
    // row so the column of icons is even and the name starts at the same x on
    // every line.
    const float iconS = g_appIconPx * scale_, iconGap = 8 * scale_;
    const float gapM = 14 * scale_;
    // The rate column is measured from the two lines it will draw, not guessed:
    // on a narrow row 128px was more than the text needed and the row gave up
    // the numbers to keep a field it did not have room for anyway.
    ImFont* mono = gMono;
    if (mono) ImGui::PushFont(mono);
    SetSize(12.f / 15.f);
    const std::string rl1 = stale ? "-" : Rate(r.downBps);
    const std::string rl2 = stale ? "-" : Rate(r.upBps);
    // The arrow is a slot beside the number, drawn later as geometry, so the
    // column is measured with it in place.
    const float arrowW = 13 * scale_;
    // One column width for every row, from the widest line a row can print, so
    // the rows do not each give up a different control as the text changes.
    const float numW = arrowW + ImGui::CalcTextSize("999.9 MB/s").x;
    SetSize(1.0f);
    if (mono) ImGui::PopFont();
    // The control cluster: two limit fields and the switch, or one field and
    // the switch when the row has to give the second field up.
    const float ctlFull = 150 * scale_;   // both fields and the switch
    const float ctlOne = 92 * scale_;     // the download field and the switch
    const float ctlNone = 34 * scale_;    // the switch alone
    const bool hasCtl = !essential;
    const float nameMax = 206 * scale_, nameMin = 90 * scale_;
    // A row gives things up in a fixed order as the width runs out: the trace
    // first, then the two rate lines, then the upload field. The name, one
    // field and the switch are measured before anything else is placed, so a
    // narrow row reads as name, numbers, switch instead of drawing over itself.
    // At 200% in a small window that is the difference between a row and a
    // pile of overlapping text.
    float room = rowW - pad * 2 - iconS - iconGap - (hasCtl ? ctlNone + gapM : 0.f);
    // The name has a floor, but a floor it cannot afford is how the name and the
    // switch end up drawn over each other on a window narrower than any of the
    // review sizes. When even the floor does not fit, the name takes what is
    // left and truncates: the switch and the icon are never pushed or overlapped.
    const float nameFloor = std::min(nameMin, std::max(0.f, room));
    const float nameW = std::clamp(room * 0.45f, nameFloor, nameMax);
    room -= nameW;
    // The rates are what the row keeps beside its name: they are the reason the
    // row exists. The limit fields come back as the width allows - one field
    // first, then the upload field - and the switch is never given up.
    const bool showRates = room >= numW + gapM;
    if (showRates) room -= numW + gapM;
    int fields = 0;
    if (hasCtl && room >= (ctlOne - ctlNone) + gapM) {
      fields = 1;
      room -= (ctlOne - ctlNone) + gapM;
    }
    if (fields == 1 && room >= (ctlFull - ctlOne) + gapM) {
      fields = 2;
      room -= (ctlFull - ctlOne) + gapM;
    }
    const bool showTrace = room >= 70 * scale_ + gapM;
    const float traceSpare = showTrace ? room - gapM : 0.f;
    const float ctlW = !hasCtl ? 0.f : (fields == 2 ? ctlFull : (fields == 1 ? ctlOne : ctlNone));
    // RTL: the name at the reading edge, then the trace, then the numbers, then
    // the controls at the far end. LTR is the mirror of the same chain.
    auto place = [&](float offset, float width) {
      return ImVec2(rtl ? (rp.x + rowW - offset - width) : (rp.x + offset), rp.y);
    };
    const ImVec2 iconP = place(pad, iconS);
    const ImVec2 nameP = place(pad + iconS + iconGap, nameW);
    const ImVec2 ctlP = place(rowW - pad - ctlW, ctlW);
    const float ratesOff = rowW - pad - ctlW - (hasCtl ? gapM : 0.f) - numW;
    const ImVec2 numP = showRates ? place(ratesOff, numW) : ImVec2(0, 0);
    const float traceOff = pad + iconS + iconGap + nameW + gapM;
    const float traceEnd = showRates ? ratesOff - gapM : (rowW - pad - ctlW - (hasCtl ? gapM : 0.f));
    const float traceW = showTrace ? std::max(0.f, std::min(traceEnd - traceOff, traceSpare)) : 0.f;
    const ImVec2 traceP = showTrace ? place(traceOff, traceW) : ImVec2(0, 0);

    // The app's own icon. On Windows it comes from the exe; until that texture
    // exists (or when extraction fails for a system or packaged app) the row
    // draws the same neutral mark, so no row is ever a letter badge.
    {
      const float iy = rp.y + rowH2 * 0.5f - iconS * 0.5f;
      void* appIcon = AppIconFor(r.name, r.path, dev_, (int)(iconS + 0.5f));
      // The app's own icon, bare on the row: no plate, no ring, no tinted
      // container behind it, and its own alpha respected. An exe that gives no
      // icon leaves the slot empty rather than filling it with a stand-in.
      if (appIcon)
        dl->AddImage((ImTextureID)appIcon, ImVec2(iconP.x, iy), ImVec2(iconP.x + iconS, iy + iconS));
    }
    const char* tag = nullptr;
    ImVec4 tagCol = t.dim;
    if (r.blocked) { tag = Tr("st_blocked", lang); tagCol = t.danger; }
    else if (r.throttled) { tag = Tr("st_throttled", lang); tagCol = t.accent2; }
    else if (r.isGame) { tag = Tr("st_game", lang); tagCol = t.accent; }
    else if (r.allowed && st_->eng->engaged()) { tag = Tr("st_allowed", lang); tagCol = t.good; }
    else if (essential) { tag = Tr("st_system", lang); tagCol = t.dim; }
    // A tag needs half the name column to itself. In a narrow row the name
    // wins: a chip beside three letters of a name says less than the name does.
    const char* tagDropped = nullptr;
    if (tag && nameW < 170 * scale_) { tagDropped = tag; tag = nullptr; }
    {
      // The name and its one tag share the line, the tag at the far end of the
      // name column, so nothing is ever drawn across the row's separator.
      float tagW = 0.f;
      SetSize(12.f / 15.f);
      if (tag) tagW = ImGui::CalcTextSize(tag).x + 14 * scale_;
      SetSize(1.0f);
      const float room3 = nameW - (tag ? tagW + 8 * scale_ : 0.f);
      std::string shown = RtlText(r.name);
      if (ImGui::CalcTextSize(shown.c_str()).x > room3) {
        while (!shown.empty() && ImGui::CalcTextSize((shown + "...").c_str()).x > room3) PopUtf8(shown);
        shown += "...";
      }
      const float nameY = rp.y + rowH2 * 0.5f - ImGui::GetTextLineHeight() * 0.5f;
      // The name sits against its icon, at the reading edge, and the tag takes
      // the far end of the column: in Arabic the name is set from the column's
      // right edge, in English from its left.
      const float nameX = rtl ? (nameP.x + nameW - ImGui::CalcTextSize(shown.c_str()).x) : nameP.x;
      dl->AddText(ImVec2(nameX, nameY),
                  ImGui::ColorConvertFloat4ToU32(r.isGame ? t.accent : Mix(t.text, t.dim, 0.12f)),
                  shown.c_str());
      if (tag) {
        SetSize(12.f / 15.f);
        const ImVec2 ts = ImGui::CalcTextSize(tag);
        const float chipH = ts.y + 6 * scale_;
        const float chipX = rtl ? nameP.x : (nameP.x + nameW - tagW);
        const ImVec2 tp(chipX, rp.y + rowH2 * 0.5f - chipH * 0.5f);
        ImVec4 chip = tagCol;
        chip.w = 0.14f;
        dl->AddRectFilled(tp, ImVec2(tp.x + tagW, tp.y + chipH), ImGui::ColorConvertFloat4ToU32(chip),
                          chipH * 0.5f);
        dl->AddText(ImVec2(tp.x + 7 * scale_, tp.y + 3 * scale_), ImGui::ColorConvertFloat4ToU32(tagCol), tag);
        SetSize(1.0f);
      }
    }

    // The trace, inset from both sides of its slot so it never runs the full
    // width of the row. A row too narrow for it drops it rather than squeezing
    // it into a sliver that reads as a scratch.
    if (showTrace && traceW > 20 * scale_) {
      const ImVec2 t0(traceP.x + 6 * scale_, traceP.y + 10 * scale_);
      const ImVec2 t1(traceP.x + traceW - 6 * scale_, traceP.y + rowH2 - 10 * scale_);
      ImVec4 line = r.blocked ? Mix(t.dim, t.bg, 0.25f)
                    : ((r.isGame || IsLight(t)) ? t.accent : Mix(t.accent, t.text, 0.25f));
      if (r.throttled) line = t.accent2;
      if (r.allowed && st_->eng->engaged()) line = t.good;
      DrawTraceHistory(dl, t0, t1, ring, ImGui::ColorConvertFloat4ToU32(line), r.blocked, 1.6f * scale_, rtl,
                       (float)std::max(r.downBps, r.upBps), (float)mx);
    }

    // The numbers, beside the trace. This is what a narrow row keeps beside its
    // name, so it is measured before anything else is placed.
    if (showRates) {
      ImFont* mono2 = gMono;
      if (mono2) ImGui::PushFont(mono2);
      SetSize(12.f / 15.f);
      const ImU32 c1 = ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.text, 0.35f));
      const ImU32 c2 = ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.text, 0.2f));
      const float w1 = ImGui::CalcTextSize(rl1.c_str()).x, w2 = ImGui::CalcTextSize(rl2.c_str()).x;
      const float lh = ImGui::GetTextLineHeight();
      // The pair reads left to right - arrow, then the number - wherever the
      // row sits, so the arrow keeps the outside edge in Arabic.
      const float x1 = rtl ? (numP.x + numW - w1) : (numP.x + arrowW);
      const float x2 = rtl ? (numP.x + numW - w2) : (numP.x + arrowW);
      const float y1 = rp.y + rowH2 * 0.5f - lh - 2 * scale_;
      const float y2 = rp.y + rowH2 * 0.5f + 2 * scale_;
      dl->AddText(ImVec2(x1, y1), c1, rl1.c_str());
      dl->AddText(ImVec2(x2, y2), c2, rl2.c_str());
      DrawRateArrow(dl, ImVec2(x1 - arrowW * 0.5f, y1 + lh * 0.5f), lh * 0.60f, c1, false, 1.3f * scale_);
      DrawRateArrow(dl, ImVec2(x2 - arrowW * 0.5f, y2 + lh * 0.5f), lh * 0.60f, c2, true, 1.3f * scale_);
      SetSize(1.0f);
      if (mono2) ImGui::PopFont();
    }

    // The limits and the block switch, at the far end of the row. The cluster
    // is anchored to that edge and built inward, so it can never be pushed off
    // the card by the width of what is beside it.
    if (!essential) {
      const float fieldW = 52 * scale_, gap = 6 * scale_, swW = 30 * scale_;
      const float ctlX = rtl ? (rp.x + pad) : (rp.x + rowW - pad - ctlW);
      const float ctlY = rp.y + rowH2 * 0.5f - ImGui::GetFrameHeight() * 0.5f;
      // Reading order from the far edge inward: the switch, then the upload
      // limit, then the download limit. With one field the upload limit is the
      // one that goes, so the switch and the download limit stay in place.
      const float xSw = rtl ? ctlX : (ctlX + fields * (fieldW + gap) + (fields ? 4 * scale_ : 0.f));
      const float xUp = rtl ? (ctlX + swW + 10 * scale_) : (ctlX + fieldW + gap);
      const float xDn = rtl ? (ctlX + swW + 10 * scale_ + (fields == 2 ? fieldW + gap : 0.f)) : ctlX;
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5 * scale_, 5 * scale_));
      bool changed = false;
      if (fields >= 1) {
        ImGui::SetCursorScreenPos(ImVec2(xDn, ctlY));
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::InputInt("##d", &rule.downKB, 0, 0)) changed = true;
        // Clamp when he is done with the field, not on every keystroke: while he
        // is typing, "2" on the way to "2000" is not a request for 200, and
        // writing 200 into the config mid-edit changes his number behind him.
        if (ImGui::IsItemDeactivatedAfterEdit()) {
          if (rule.downKB > 0 && rule.downKB < 200) rule.downKB = 200;
          changed = true;
        }
      }
      if (fields == 2) {
        ImGui::SetCursorScreenPos(ImVec2(xUp, ctlY));
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::InputInt("##u", &rule.upKB, 0, 0)) changed = true;
        if (ImGui::IsItemDeactivatedAfterEdit()) {
          if (rule.upKB > 0 && rule.upKB < 200) rule.upKB = 200;
          changed = true;
        }
      }
      ImGui::SetCursorScreenPos(ImVec2(xSw, ctlY));
      if (Toggle("##b", &rule.block, t)) changed = true;
      ImGui::PopStyleVar();
      if (changed) {
        rule.downKB = std::clamp(rule.downKB, 0, 10000000);
        rule.upKB = std::clamp(rule.upKB, 0, 10000000);
        // The 200 KB/s floor is applied where the value is enforced, not here:
        // flipping the block switch on a row that carries an older number must
        // not quietly rewrite his rate. The fields clamp when he finishes
        // editing them, which is the only moment he is asking for a number.
        std::lock_guard<std::mutex> lk(cfg.m);
        cfg.rules[r.name] = rule;
        cfg.dirty = true;
      }
    }
    // Nothing the ladder drops becomes unreachable. A row that had to give up
    // its rates, a limit field or its tag says so on hover, in its own detail,
    // so a narrow window costs the row its width and not its information. A
    // row with nothing hidden never shows this, so the wide screen is untouched.
    const int hidFields = hasCtl ? (fields == 0 ? 2 : (fields == 1 ? 1 : 0)) : 0;
    const int hidRates = showRates ? 0 : 2;
    const int nHidden = hidFields + hidRates + (tagDropped ? 1 : 0);
    static ImGuiID hovId = 0;
    static double hovAt = 0;
    const bool over = ImGui::IsMouseHoveringRect(rp, ImVec2(rp.x + rowW, rp.y + rowH2)) &&
                      !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (!over) {
      if (hovId == gid) hovId = 0;
    } else if (hovId != gid) {
      hovId = gid;
      hovAt = ImGui::GetTime();
    }
    if (nHidden > 0 && over && hovId == gid && ImGui::GetTime() - hovAt > 0.4) {
      struct L { const char* k; std::string v; bool stack; };
      auto cap = [&](int kb) { return kb > 0 ? (std::to_string(kb) + " KB/s") : std::string(Tr("no_cap", lang)); };
      auto build = [&](bool wrap) {
        std::vector<L> ls;
        // The status word is the first pair, because it is the one thing the row
        // carries no number for: on a narrow row the chip is dropped and the
        // word would otherwise exist at 1.0 and vanish at 200%.
        if (tagDropped) ls.push_back({Tr("status", lang), std::string(tagDropped), wrap});
        if (hidFields == 2) ls.push_back({Tr("limit_down", lang), cap(rule.downKB), wrap});
        if (hidFields >= 1) ls.push_back({Tr("limit_up", lang), cap(rule.upKB), wrap});
        // The two rates are named rather than arrowed here: the panel has room
        // for the words the row could not carry, and a word cannot be mistaken
        // for the other direction.
        if (hidRates) {
          ls.push_back({Tr("down", lang), rl1, wrap});
          ls.push_back({Tr("up", lang), rl2, wrap});
        }
        return ls;
      };
      const float psz = 10 * scale_, lh = 17 * scale_, colGap = 14 * scale_;
      SetSize(12.f / 15.f);
      const ImVec2 ttl = ImGui::CalcTextSize(Tr("row_more", lang));
      const ImVec2 wp = ImGui::GetWindowPos();
      const ImVec2 ws = ImGui::GetWindowSize();
      const ImVec2 ds = ImGui::GetIO().DisplaySize;
      const float availW = std::max(80 * scale_, ws.x - 8 * scale_);
      float labW = 0.f, valW = 0.f, needW = 0.f;
      int nlines = 0;
      auto measure = [&](const std::vector<L>& ls) {
        SetSize(13.f / 15.f);
        labW = valW = 0.f;
        nlines = 0;
        for (auto& l : ls) {
          if (l.k && !l.stack) labW = std::max(labW, ImGui::CalcTextSize(l.k).x);
          if (l.k && l.stack) valW = std::max(valW, ImGui::CalcTextSize(l.k).x);
          valW = std::max(valW, ImGui::CalcTextSize(l.v.c_str()).x);
          nlines += (l.k && l.stack) ? 2 : 1;
        }
        needW = labW + (labW > 0 ? colGap : 0.f) + valW;
      };
      std::vector<L> lines = build(false);
      measure(lines);
      // A panel wider than the list would hang out of the card, so the labels
      // and their numbers stack, and the two rate lines go one above the other,
      // until the panel fits the card at any width.
      if (needW + psz * 2 > availW) {
        lines = build(true);
        measure(lines);
      }
      const float pw = std::min(availW, std::max(ttl.x, needW) + psz * 2);
      const float ph = psz * 2 + ttl.y + 6 * scale_ + (float)nlines * lh;
      // The panel stays inside the list it belongs to, so it never climbs over
      // the bar at the top of the window or hangs out of the card sideways; when
      // the list has no room for it, it overlaps its own row instead.
      const float wy0 = wp.y + 4 * scale_, wy1 = wp.y + ws.y - 4 * scale_;
      float py = rp.y + rowH2 + 6 * scale_;
      if (py + ph > wy1) py = rp.y - ph - 6 * scale_;
      if (py < wy0)
        py = std::clamp(rp.y + rowH2 * 0.5f - ph * 0.5f, wy0,
                        std::max(wy0, std::min(wy1 - ph, ds.y - ph - 8 * scale_)));
      float px = rtl ? (wp.x + ws.x - pad - pw) : (wp.x + pad);
      px = std::clamp(px, wp.x + 4 * scale_,
                      std::max(wp.x + 4 * scale_, wp.x + ws.x - pw - 4 * scale_));
      ImDrawList* fdl = ImGui::GetForegroundDrawList();
      ImVec4 pbg = Mix(t.cardHi, t.bg, 0.10f);
      pbg.w = 1.0f;
      // A shadow under the panel so it reads as a thing floating over the rows
      // in both themes, where a border alone on a light card barely shows.
      fdl->AddRectFilled(ImVec2(px, py + 4 * scale_), ImVec2(px + pw, py + ph + 4 * scale_),
                         IM_COL32(0, 0, 0, IsLight(t) ? 26 : 60), 12 * scale_);
      fdl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), ImGui::ColorConvertFloat4ToU32(pbg),
                         10 * scale_);
      fdl->AddRect(ImVec2(px, py), ImVec2(px + pw, py + ph), ImGui::ColorConvertFloat4ToU32(t.border),
                   10 * scale_);
      SetSize(12.f / 15.f);
      fdl->AddText(ImVec2(rtl ? (px + pw - psz - ttl.x) : (px + psz), py + psz),
                   ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.text, 0.3f)), Tr("row_more", lang));
      SetSize(13.f / 15.f);
      float ly = py + psz + ttl.y + 6 * scale_;
      for (auto& l : lines) {
        if (l.k) {
          const float kw = ImGui::CalcTextSize(l.k).x;
          fdl->AddText(ImVec2(rtl ? (px + pw - psz - kw) : (px + psz), ly),
                       ImGui::ColorConvertFloat4ToU32(t.dim), l.k);
          if (l.stack) ly += lh;
        }
        const float vw2 = ImGui::CalcTextSize(l.v.c_str()).x;
        // A value with a label beside it sits in the far column; on its own, or
        // under a label that had to stack, it holds the reading edge.
        const float vx = (l.k && !l.stack)
                             ? (rtl ? (px + psz + (valW - vw2)) : (px + pw - psz - vw2))
                             : (rtl ? (px + pw - psz - vw2) : (px + psz));
        fdl->AddText(ImVec2(vx, ly), ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.dim, 0.08f)),
                     l.v.c_str());
        ly += lh;
      }
      SetSize(1.0f);
    }
    ImGui::PopID();
  }
  CardEnd();
}


void UiRuntime::drawApps() {
  Config& cfg = *st_->cfg;
  int lang = 0, theme = 0, threshold = 15;
  bool showAll = false;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    showAll = cfg.showAll;
    threshold = cfg.pingThreshold;
  }
  const Theme& t = GetTheme(theme);
  const float gap = 14 * scale_;
  float availW = ImGui::GetContentRegionAvail().x;
  const float availH = ImGui::GetContentRegionAvail().y;
  // On a 1580px window a two-column dashboard stretched edge to edge puts the
  // app name and its numbers a foot apart. The band keeps a readable width and
  // centres itself in whatever is left.
  const float maxBand = 1240 * scale_;
  if (availW > maxBand) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availW - maxBand) * 0.5f);
    availW = maxBand;
  }
  if (!st_->engineOk) {
    CardBegin("##appserr", ImVec2(availW, availH), t, scale_);
    ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
    TxtWrap(Tr("eng_err", lang));
    ImGui::PopStyleColor();
    TxtWrap(st_->engineErr.c_str());
    CardEnd();
    return;
  }
  // Two surfaces: the table, and the ping reading that explains what the
  // numbers in it are doing to the game. The reading sits on the reading
  // start side, so it moves with the language.
  // The mock's grid is 1.45fr / 1fr with a 14px gutter, so the reading card
  // gets exactly its share of what is left after the gutter.
  const float pingW = std::max(240 * scale_, std::min(430 * scale_, (availW - gap) / 2.6f));
  const float tableW = availW - pingW - gap;
  // The mock only filled its frame because it carried twelve rows into a fixed
  // 680px window. On a real machine four rows inside a full-height card is
  // 400px of dead air inside a border, which is what read as scattered. The
  // card now takes the height its own contents need, up to the window, and
  // both cards in the row share that height so the pair still reads as one
  // band. Rows stretch a little to close the gap, and never past 56px.
  int shown = 0;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    for (auto& r : rows_) {
      bool essential = IsEssentialName(r.name);
      bool hasRule = cfg.rules.find(r.name) != cfg.rules.end();
      if (essential && !showAll && !r.isGame && r.name != "discord.exe" && !hasRule && !r.blocked &&
          !r.throttled)
        continue;
      shown++;
    }
  }
  // The mock filled its frame because it carried twelve rows into it. On a
  // machine with three, filling the frame the same way gives 150px rows with
  // the text stranded at the top, which is worse than the gap it removes. So
  // the cards take the height their contents need, both of them share that
  // height, and the rows stretch only inside a 40-72px band.
  // Rows keep one height and the card is measured from them. Stretching the
  // rows to fill a card and then asking the table for the same space twice
  // rounded the two numbers apart, and the last row came out clipped behind a
  // scrollbar in a card that was supposed to fit it.
  const float padY = 40 * scale_, titleBlock = 38 * scale_, theadH = 26 * scale_;
  const float rowBase = 44 * scale_;
  const float tableNat = padY + titleBlock + theadH + shown * rowBase + 24 * scale_;
  // The ping card is measured against the 180px plot it actually draws. It
  // budgeted 90px, so on a screen with one or two apps the plot was squashed to
  // half the height the Ping tab gives it.
  // 72px of item spacing is what the six Dummies between the title and the
  // sentence actually cost; without it the card was one text line short and the
  // last line of the footer was clipped.
  const float pingNat = padY + titleBlock + 46 * scale_ + 18 * scale_ + 12 * scale_ + 180 * scale_ +
                        40 * scale_ + 72 * scale_;
  const float cardH = std::min(std::max(std::max(tableNat, pingNat) + 16 * scale_, 224 * scale_),
                               std::max(300 * scale_, availH));
  // The reading card sets the height of the band, so the table closes its own
  // gap by giving each row a little more: a roomy row reads as room, where
  // 150px of dead air under the last one read as a layout bug.
  float rowH = rowBase;
  if (shown > 0 && cardH > tableNat) rowH = std::min(56 * scale_, rowBase + (cardH - tableNat) / (float)shown);
  // The design puts the two totals in a band across the top, with the traces
  // under them at full width. The reading card that used to share the row with
  // the table has a tab of its own, so it is not repeated here.
  (void)pingW;
  (void)tableW;
  (void)cardH;
  (void)rowH;
  const float bandH = std::min(180 * scale_, availH * 0.45f);
  // Two totals side by side need room for two hero numbers. Below that they
  // stack: a number that runs out of its own card reads as a broken card.
  // At a narrow width the two hero cards are not drawn at all: the same two
  // numbers are already in the command bar, and on a 200% screen in a small
  // window they were eating the whole page and pushing the rows - the thing the
  // page is for - below the fold.
  const bool hideTotals = availW < 520 * scale_;
  const float halfW = (availW - gap) * 0.5f;
  const double nowT = ImGui::GetTime();
  const double dTot = st_->eng->totalDownBps(), uTot = st_->eng->totalUpBps();
  if (!hideTotals) {
    if (lang == 1) {
      TotalCard("##totd", halfW, bandH, true, t, scale_, lang, dTot, nowT);
      ImGui::SameLine(0, gap);
      TotalCard("##totu", halfW, bandH, false, t, scale_, lang, uTot, nowT);
    } else {
      TotalCard("##totu", halfW, bandH, false, t, scale_, lang, uTot, nowT);
      ImGui::SameLine(0, gap);
      TotalCard("##totd", halfW, bandH, true, t, scale_, lang, dTot, nowT);
    }
    ImGui::Dummy(ImVec2(0, gap));
  }
  // Whatever the band left is the card's height, measured after the band is on
  // screen so no spacing rule can push it past the window edge.
  const float tracesH = std::max(160 * scale_, ImGui::GetContentRegionAvail().y - 22 * scale_);
  drawAppsTable(t, lang, showAll, availW, tracesH, rowH);
}


// A long exe name must never run under the Remove button, in either direction:
// Arabic draws the row from the right and a name that does not fit used to be
// clipped from its start, which read as a different program.
static std::string FitName(const std::string& name, float maxW) {
  if (ImGui::CalcTextSize(name.c_str()).x <= maxW) return name;
  std::string out = name;
  while (!out.empty() && ImGui::CalcTextSize((out + "...").c_str()).x > maxW) PopUtf8(out);
  return out + "...";
}

void UiRuntime::drawGame() {
  Config& cfg = *st_->cfg;
  std::unique_lock<std::mutex> lk(cfg.m);
  int lang = cfg.lang;
  const Theme& t = GetTheme(cfg.theme);
  bool gm = cfg.gameMode;
  bool strict = cfg.strictCut;
  bool ov = cfg.overlay;
  bool autoGm = cfg.autoGameMode;
  bool osdIn = cfg.osdInGame;
  int oLay = cfg.osdLayout, oCor = cfg.osdCorner, oMask = cfg.osdMask, oThm = cfg.osdTheme;
  int bg = cfg.bgLimitKB;
  std::vector<std::string> games = cfg.games;
  std::vector<std::string> noGames = cfg.gameExclude;
  std::vector<std::string> allow = cfg.allow;
  lk.unlock();
  bool changed = false;
  std::string det = st_->eng->detectedGame();
  const std::string detShown = RtlText(det);
  bool engaged = st_->eng->engaged();

  if (g_gameScrollDemo > 0) {
    // Screenshot aid: park the Game Mode tab so the overlay settings block is on
    // screen, not at the very bottom past it.
    // The page owns the scroll now that the tab's own wrapper child is gone.
    static int shown = 0;
    if (shown < 4) {
      const float maxY = ImGui::GetScrollMaxY();
      ImGui::SetScrollY(maxY > 260.0f ? maxY - 240.0f : maxY);
      shown++;
    }
  }
  const float cardW = ImGui::GetContentRegionAvail().x;
  const float gap = 12 * scale_;
  CardBeginAuto("##gmstate", cardW, t, scale_);
  if (gRtl) {
    // Mirrored row, built left to right because SameLine only ever advances to
    // the right: pill, then the switch, then the words, with the whole cluster
    // hugging the right edge. Measuring the pieces first is what keeps the
    // words from landing on top of the pill.
    const char* st = engaged ? Tr("gm_on", lang)
                   : !det.empty() ? Tr("detected", lang)
                                  : Tr("no_game", lang);
    const float scl = ImGui::GetFontSize() / 13.f;
    const float pw = ImGui::CalcTextSize(st).x + 30 * scl;
    const float th = ImGui::GetFrameHeight() * 0.78f, tw = th * 1.85f;
    const float lw = ImGui::CalcTextSize(Tr("game_toggle", lang)).x;
    const float total = pw + 26 * scale_ + tw + 16 * scale_ + lw;
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    ImGui::AlignTextToFramePadding();
    const float startX = maxX - total;
    if (startX > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(startX);
    if (engaged)
      Pill(st, Mix(t.card, t.good, 0.40f), t.text);
    else if (!det.empty())
      Pill(st, Mix(t.card, t.accent, 0.35f), t.text);
    else
      Pill(st, t.cardHi, t.dim);
    ImGui::SameLine(0, 26 * scale_);
    if (Toggle("##gm", &gm, t)) changed = true;
    ImGui::SameLine(0, 16 * scale_);
    ImGui::TextUnformatted(Tr("game_toggle", lang));
  } else {
    ImGui::AlignTextToFramePadding();
    Txt(Tr("game_toggle", lang));
    ImGui::SameLine(0, 16 * scale_);
    if (Toggle("##gm", &gm, t)) changed = true;
    ImGui::SameLine(0, 26 * scale_);
    if (engaged)
      Pill(Tr("gm_on", lang), Mix(t.card, t.good, 0.40f), t.text);
    else if (!det.empty())
      Pill(Tr("detected", lang), Mix(t.card, t.accent, 0.35f), t.text);
    else
      Pill(Tr("no_game", lang), t.cardHi, t.dim);
  }
  TxtBody(Tr("game_hint", lang));

  ImGui::Dummy(ImVec2(0, 6));
  if (gRtl && det.empty()) {
    // Mirrored: the answer sits at the far end and the label against the right.
    // Drawn with TextUnformatted, not Txt: Txt would right-align the answer
    // itself and then the label would land outside the card.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(st_->eng->launcherRunning() ? Tr("launcher", lang) : Tr("no_game", lang));
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtEnd(Tr("detected", lang));
    ImGui::PopStyleColor();
  } else if (gRtl) {
    // Mirrored: the button sits at the far end, the name beside it, the label
    // against the right edge.
    if (engaged) {
      if (ImGui::Button(Lbl("exit_gm", lang, "exitgm").c_str(), ImVec2(150 * scale_, 0))) st_->eng->disengage();
    } else if (ImGui::Button(Lbl("enter_gm", lang, "entergm").c_str(), ImVec2(210 * scale_, 0))) {
      st_->eng->engage(det);
    }
    ImGui::SameLine(0, 18 * scale_);
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
    ImGui::AlignTextToFramePadding();
    Txt(detShown.c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtEnd(Tr("detected", lang));
    ImGui::PopStyleColor();
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    ImGui::AlignTextToFramePadding();
    Txt(Tr("detected", lang));
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (!det.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
      ImGui::AlignTextToFramePadding();
      Txt(detShown.c_str());
      ImGui::PopStyleColor();
      ImGui::SameLine(0, 18 * scale_);
      if (engaged) {
        if (ImGui::Button(Lbl("exit_gm", lang, "exitgm").c_str(), ImVec2(150 * scale_, 0))) st_->eng->disengage();
      } else if (ImGui::Button(Lbl("enter_gm", lang, "entergm").c_str(), ImVec2(210 * scale_, 0))) {
        st_->eng->engage(det);
      }
    } else {
      ImGui::AlignTextToFramePadding();
      Txt(st_->eng->launcherRunning() ? Tr("launcher", lang) : Tr("no_game", lang));
    }
  }
  if (engaged) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    {
      char gmLine[256];
      std::snprintf(gmLine, sizeof gmLine, "%s %s", Tr("gm_only", lang), st_->eng->engagedGame().c_str());
      TxtWrap(gmLine);
    }
    ImGui::PopStyleColor();
  }

  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  CardBeginAuto("##gmmode", cardW, t, scale_);
  Txt(Tr("mode_title", lang));
  // The two outcomes are a choice between equals, so they are one segmented
  // control: the selected side is filled with the accent. Raw radio circles
  // drew as two dark rings with no way to see which one was on.
  const std::string cutLbl = Lbl("mode_cut", lang, "mcs");
  const std::string slowLbl = Lbl("mode_slow", lang, "mss");
  const char* modeLabels[2] = {cutLbl.c_str(), slowLbl.c_str()};
  int modeSel = strict ? 0 : 1;
  if (SegN("##gmmode2", &modeSel, t, scale_, modeLabels, 2)) {
    strict = (modeSel == 0);
    changed = true;
  }
  if (!strict) {
    ImGui::Dummy(ImVec2(0, 4 * scale_));
    // The label was in both languages from the start and was never drawn: a
    // slider with a number and KB/s beside it explains nothing.
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("bg_limit", lang));
    ImGui::PopStyleColor();
    if (gRtl) ItemRight(320 * scale_);
    ImGui::SetNextItemWidth(320 * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14 * scale_, 5 * scale_));
    if (ImGui::SliderInt("##bg", &bg, 8, 1024, "%d KB/s")) changed = true;
    ImGui::PopStyleVar();
  }
  ImGui::Dummy(ImVec2(0, 6));
  if (ToggleEndRow("##ov", &ov, Tr("overlay_btn", lang), t, scale_)) changed = true;
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtWrap(Tr("overlay_hint", lang));
  Txt(Tr("gm_hotkey", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 6));
  if (ToggleEndRow("##autogm", &autoGm, Tr("autogm_btn", lang), t, scale_)) changed = true;
  TxtBody(Tr("autogm_hint", lang));
  ImGui::Dummy(ImVec2(0, 6));
  if (ToggleEndRow("##osdin", &osdIn, Tr("osd_btn", lang), t, scale_)) changed = true;
  TxtBody(Tr("osd_hint", lang));
  {
    const char* lay[3] = {"osd_row", "osd_stack", "osd_grid"};
    const char* cor[4] = {"osd_tl", "osd_tr", "osd_bl", "osd_br"};
    const char* thm[4] = {"osd_th0", "osd_th1", "osd_th2", "osd_th3"};
    const char* rd[6] = {"FPS", "TEMP", "RAM", "PING", "NET", "GPU"};
    const int rbit[6] = {1, 2, 4, 8, 16, 64};
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushID("osdopts");
    // In Arabic a row of choices reads right to left, so the first option has to
    // sit at the right edge. SameLine only ever grows to the right, so the row
    // is drawn in reverse and the reading order matches the English one.
    auto pillRow = [&](const char* const* keys, int n, int& value, const char* idPrefix) {
      for (int k = 0; k < n; k++) {
        const int i = gRtl ? (n - 1 - k) : k;
        if (k) ImGui::SameLine();
        if (ImGui::RadioButton(Lbl(keys[i], lang, (std::string(idPrefix) + std::to_string(i)).c_str()).c_str(),
                               value == i)) {
          value = i;
          changed = true;
        }
      }
    };
    pillRow(lay, 3, oLay, "ol");
    pillRow(cor, 4, oCor, "oc");
    pillRow(thm, 4, oThm, "ot");
    for (int i = 0; i < 6; i++) {
      if (i) ImGui::SameLine();
      bool on = (oMask & rbit[i]) != 0;
      if (ImGui::Checkbox((std::string(rd[i]) + "##orm" + std::to_string(i)).c_str(), &on)) { oMask = on ? (oMask | rbit[i]) : (oMask & ~rbit[i]); changed = true; }
    }
    ImGui::PopID();
  }

  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  CardBeginAuto("##gmgames", cardW, t, scale_);
  // Both lists are the same object twice: an inset surface of its own, one
  // quiet Remove at the far end of each row, and an add row whose field sits
  // at the reading edge. In Arabic that is the right edge, where a reader
  // looks for the thing they are meant to fill. The old row grew left to
  // right in both languages and clustered all three controls at the wrong end.
  auto quietRemove = [&](const char* suffix) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Mix(t.cardHi, t.text, 0.10f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Mix(t.cardHi, t.text, 0.16f));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    const bool hit = ImGui::SmallButton(Lbl("remove", lang, suffix).c_str());
    ImGui::PopStyleColor(4);
    return hit;
  };
  const float rowPitch = ImGui::GetFrameHeightWithSpacing();
  // The surface is a whole number of rows tall plus its own padding: a height
  // that ignores the padding clips the last row through the middle.
  auto nameList = [&](const char* id, std::vector<std::string>& v, int rows, bool scrollBar) {
    const float h = rowPitch * (float)rows + ImGui::GetStyle().WindowPadding.y * 2 + 8;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Mix(t.cardHi, t.dim, 0.10f));
    ImGui::PushStyleColor(ImGuiCol_Border, Mix(t.card, t.text, 0.07f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12 * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * scale_, 8 * scale_));
    ImGui::BeginChild(id, ImVec2(0, h),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                      scrollBar ? ImGuiWindowFlags_AlwaysVerticalScrollbar : ImGuiWindowFlags_None);
    int rm = -1;
    for (size_t i = 0; i < v.size(); i++) {
      if (i) RowSep(scale_);
      ImGui::PushID((int)i);
      ImGui::AlignTextToFramePadding();
      const float nameW = ImGui::GetContentRegionAvail().x - 96 * scale_;
      // Arabic draws the row from the right, so Remove sits at the far end and
      // the exe name against the reading edge.
      if (gRtl) {
        if (quietRemove("r")) rm = (int)i;
        ImGui::SameLine();
        TxtEnd(FitName(RtlText(v[i]), nameW).c_str());
      } else {
        Txt(FitName(RtlText(v[i]), nameW).c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 90 * scale_);
        if (quietRemove("r")) rm = (int)i;
      }
      ImGui::PopID();
    }
    if (v.empty()) {
      TxtBody(Tr("list_empty", lang));
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    return rm;
  };
  auto addRow = [&](const char* comboId, const char* fieldId, const char* addSuffix, char* buf,
                    size_t bufLen, std::vector<std::string>& list) {
    const float comboW = 230 * scale_, fieldW = 250 * scale_, g2 = 8 * scale_;
    const std::string addLbl = Lbl("add", lang, addSuffix);
    const float btnW = ImGui::CalcTextSize(addLbl.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    const float minX = ImGui::GetWindowContentRegionMin().x;
    const float total = comboW + fieldW + btnW + 2 * g2;
    float xCombo = ImGui::GetCursorPosX(), xField, xBtn;
    if (gRtl && minX + total <= maxX) {
      xField = maxX - fieldW;
      xBtn = xField - g2 - btnW;
      xCombo = xBtn - g2 - comboW;
    } else {
      xField = xCombo + comboW + g2;
      xBtn = xField + fieldW + g2;
    }
    ImGui::SetCursorPosX(xCombo);
    ImGui::SetNextItemWidth(comboW);
    if (ImGui::BeginCombo(comboId, Tr("add_running", lang))) {
      for (auto& r : rows_) {
        if (std::find(list.begin(), list.end(), r.name) != list.end()) continue;
        const std::string shownName = RtlText(r.name);
        ImGui::PushID(r.name.c_str());
        if (ImGui::Selectable(shownName.c_str())) {
          list.push_back(r.name);
          changed = true;
        }
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    ImGui::SameLine(xField);
    ImGui::SetNextItemWidth(fieldW);
    ImGui::InputTextWithHint(fieldId, Tr("add_manual", lang), buf, bufLen);
    ImGui::SameLine(xBtn);
    if (ImGui::Button(addLbl.c_str()) && buf[0]) {
      std::string n = Lower(buf);
      if (std::find(list.begin(), list.end(), n) == list.end()) list.push_back(n);
      buf[0] = 0;
      changed = true;
    }
  };

  Txt(Tr("allow_list", lang));
  TxtBody(Tr("allow_hint", lang));
  // A list must never end in a row cut through the middle: the region is a
  // whole number of rows tall, and when there is more to scroll the bar is
  // always drawn, so a cut row cannot read as a broken list.
  const int fitRows = std::min(3, std::max(2, (int)allow.size()));
  const int rmAllow = nameList("##allow", allow, fitRows, (int)allow.size() > fitRows);
  ImGui::Dummy(ImVec2(0, 6));
  addRow("##runallow", "##manallow", "addallow", manualAllow_, sizeof manualAllow_, allow);
  if (rmAllow >= 0) { allow.erase(allow.begin() + rmAllow); changed = true; }

  ImGui::Dummy(ImVec2(0, 8));
  Txt(Tr("games_list", lang));
  const int gameRows = std::min(4, std::max(3, (int)games.size()));
  int removeIdx = nameList("##games", games, gameRows, (int)games.size() > gameRows);
  ImGui::Dummy(ImVec2(0, 6));
  addRow("##running", "##manual", "addbtn", manualGame_, sizeof manualGame_, games);
  if (removeIdx >= 0) { games.erase(games.begin() + removeIdx); changed = true; }

  // The other side of the same question: programs that are never a game,
  // whatever they draw. This is the list that keeps the overlay off an ordinary
  // application, and the one he can correct when it gets one wrong.
  ImGui::Dummy(ImVec2(0, 10));
  Txt(Tr("games_never", lang));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtBody(Tr("games_never_note", lang));
  ImGui::PopStyleColor();
  const int noRows = std::min(4, std::max(3, (int)noGames.size()));
  int removeNo = nameList("##nogames", noGames, noRows, (int)noGames.size() > noRows);
  ImGui::Dummy(ImVec2(0, 6));
  addRow("##notrunning", "##notmanual", "addbtn", manualNoGame_, sizeof manualNoGame_, noGames);
  if (removeNo >= 0) { noGames.erase(noGames.begin() + removeNo); changed = true; }
  CardEnd();

  if (changed) {
    lk.lock();
    cfg.gameMode = gm;
    cfg.strictCut = strict;
    cfg.overlay = ov;
    cfg.autoGameMode = autoGm;
    cfg.osdInGame = osdIn;
    cfg.osdLayout = oLay;
    cfg.osdCorner = oCor;
    cfg.osdMask = oMask;
    cfg.osdTheme = oThm;
    cfg.bgLimitKB = bg;
    cfg.games = games;
    cfg.gameExclude = noGames;
    cfg.allow = allow;
    cfg.dirty = true;
  }
}

void UiRuntime::drawPing() {
  Config& cfg = *st_->cfg;
  int lang = 0, theme = 0, th = 15;
  bool on = false;
  char target[96];
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    on = cfg.pingGuard;
    th = cfg.pingThreshold;
    std::snprintf(target, sizeof target, "%s", cfg.pingTarget.c_str());
  }
  const Theme& t = GetTheme(theme);
  bool changed = false;
  const float gap = 12 * scale_;
  const float availW = ImGui::GetContentRegionAvail().x;
  const float availH = ImGui::GetContentRegionAvail().y;
  // The reading and the chart are the hero; the switches that steer them are
  // a quieter card underneath, so the tab is not a form with a picture in it.
  // The reading keeps a band of its own and the switches under it take exactly
  // the height their contents need. Giving the controls whatever was left cut
  // the last line off at the window edge on a 768px screen.
  // The hero needs room for its heading, the 180px plot and its sentence: a
  // 50% split of a 768px window left the plot 126px and pushed the sentence
  // out of the card entirely.
  const float heroH = std::clamp(availH * 0.62f, 300 * scale_, 420 * scale_);
  drawPingHero(t, lang, availW, heroH, th);
  ImGui::Dummy(ImVec2(0, gap));
  CardBeginAuto("##pingctl", availW, t, scale_);
  if (ToggleEndRow("##pg", &on, Tr("ping_toggle", lang), t, scale_)) changed = true;
  TxtBody(Tr("ping_hint", lang));
  ImGui::Dummy(ImVec2(0, 4 * scale_));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  Txt(Tr("ping_target", lang));
  ImGui::PopStyleColor();
  if (gRtl) ItemRight(260 * scale_);
  ImGui::SetNextItemWidth(260 * scale_);
  ItemRight(260 * scale_);
  if (ImGui::InputText("##pt", target, sizeof target)) changed = true;
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  Txt(Tr("ping_thresh", lang));
  ImGui::PopStyleColor();
  ImGui::SetNextItemWidth(320 * scale_);
  ItemRight(320 * scale_);
  if (ImGui::SliderInt("##th", &th, 5, 100, "+%d ms")) changed = true;
  TxtBody(Tr("ping_chart_hint", lang));
  CardEnd();
  if (changed) {
    std::lock_guard<std::mutex> lk(cfg.m);
    cfg.pingGuard = on;
    cfg.pingThreshold = th;
    cfg.pingTarget = target;
    cfg.dirty = true;
  }
}

void UiRuntime::drawDoctor() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  bool pg;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    pg = cfg.pingGuard;
  }
  const Theme& t = GetTheme(theme);
  DoctorSnapshot s = doctor_.snapshot();
  const DoctorInput& in = s.in;
  bool hasData = s.running || s.done;
  const float gap = 12 * scale_;
  const float availW = ImGui::GetContentRegionAvail().x;
  const float availH = ImGui::GetContentRegionAvail().y;
  // The path card hugs its content; the verdict gets what is left, so no card
  // carries a band of empty space under its own drawing.
  const float docTop = ImGui::GetCursorScreenPos().y;
  CardBeginAuto("##docpath", availW, t, scale_);

  TxtBody(Tr("doc_intro", lang));
  if (s.demo) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.70f, 0.25f, 1.f));
    Txt("DEMO DATA (screenshot test, not a real measurement)");
    ImGui::PopStyleColor();
  }
  ImGui::Dummy(ImVec2(0, 4));
  if (s.running) {
    if (ImGui::Button(Lbl("doc_stop", lang, "docstop").c_str())) doctor_.cancel();
    ImGui::SameLine();
    ImGui::ProgressBar(s.progress, ImVec2(260 * scale_, 0), "");
    ImGui::SameLine();
    TxtEnd(Tr("doc_running", lang));
  } else {
    if (ButtonStart(Lbl(s.done ? "doc_again" : "doc_start", lang, "docgo").c_str())) doctor_.start(45);
  }
  ImGui::Dummy(ImVec2(0, 6));

  // ---- the path: PC - (Wi-Fi or cable) - router - provider line - internet ----
  const ImVec4 warn(0.93f, 0.70f, 0.25f, 1.f);
  auto lossy = [](const DoctorTarget& x) { return x.sent >= 20 && x.lossPct() >= 1.5; };
  auto silent = [](const DoctorTarget& x) { return x.sent >= 20 && x.lossPct() >= 90.0; };
  // 0 unknown, 1 good, 2 warn, 3 bad
  int segA = 0, segB = 0;
  char capA[48] = "", capB[48] = "";
  if (hasData && in.haveGateway && in.gw.sent >= 20) {
    segA = lossy(in.gw) ? 3 : (in.gw.jitter > 12 || in.gw.maxMs > 100 ? 2 : 1);
    std::snprintf(capA, sizeof capA, "%.1f%%  %.0f ms", in.gw.lossPct(), in.gw.avg);
  }
  if (hasData && in.net[0].sent >= 20 && in.net[1].sent >= 20) {
    bool a = lossy(in.net[0]) && !silent(in.net[0]), b = lossy(in.net[1]) && !silent(in.net[1]);
    if (silent(in.net[0]) && silent(in.net[1])) segB = 2;
    else if (a && b) segB = 3;
    else if (a || b) segB = 2;
    else segB = (in.net[0].jitter > 20 || in.net[1].jitter > 20) ? 2 : 1;
    double l = std::max(in.net[0].lossPct(), in.net[1].lossPct());
    double ms = (in.net[0].avg + in.net[1].avg) / 2;
    std::snprintf(capB, sizeof capB, "%.1f%%  %.0f ms", l, ms);
  }
  auto col = [&](int st) { return st == 1 ? t.good : st == 2 ? warn : st == 3 ? t.danger : t.dim; };
  {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float W = ImGui::GetContentRegionAvail().x;
    float H = 112 * scale_;
    dl->AddRectFilled(p, ImVec2(p.x + W, p.y + H), ImGui::ColorConvertFloat4ToU32(t.cardHi), 14 * scale_);
    const int N = 4;
    float pad = 70 * scale_;
    float x[N];
    for (int i = 0; i < N; i++) {
      float f = (float)i / (N - 1);
      x[i] = p.x + pad + (W - 2 * pad) * (lang == 1 ? 1.f - f : f);
    }
    float cy = p.y + 38 * scale_;
    float r = 17 * scale_;
    // segments: 0-1 (PC to router), 1-2 and 2-3 (router, provider line, internet)
    int segs[3] = {segA, segB, segB};
    for (int i = 0; i < 3; i++)
      dl->AddLine(ImVec2(x[i], cy), ImVec2(x[i + 1], cy), ImGui::ColorConvertFloat4ToU32(col(segs[i])), 5 * scale_);
    const char* nameKeys[N] = {"doc_n_pc", "doc_n_router", "doc_n_isp", "doc_n_net"};
    int nodeSt[N] = {hasData ? 1 : 0, segA == 0 ? 0 : (segA == 3 ? 3 : 1), segB, segB};
    // The router node reflects the PC-router leg; the provider and internet nodes the outward leg.
    nodeSt[1] = segA;
    for (int i = 0; i < N; i++) {
      dl->AddCircleFilled(ImVec2(x[i], cy), r, ImGui::ColorConvertFloat4ToU32(t.cardHi));
      dl->AddCircle(ImVec2(x[i], cy), r, ImGui::ColorConvertFloat4ToU32(col(nodeSt[i])), 0, 3.5f * scale_);
      const char* nm = Tr(nameKeys[i], lang);
      float w = ImGui::CalcTextSize(nm).x;
      dl->AddText(ImVec2(x[i] - w / 2, cy + r + 8 * scale_), ImGui::ColorConvertFloat4ToU32(t.text), nm);
    }
    const char* linkName = Tr(in.wifi ? "doc_n_wifi" : "doc_n_cable", lang);
    float lw = ImGui::CalcTextSize(linkName).x;
    float mx = (x[0] + x[1]) / 2;
    dl->AddText(ImVec2(mx - lw / 2, cy - r - 18 * scale_), ImGui::ColorConvertFloat4ToU32(t.dim), hasData ? linkName : "");
    float ay = cy + r + 8 * scale_ + ImGui::GetTextLineHeight() + 4 * scale_;
    if (capA[0]) {
      float w = ImGui::CalcTextSize(capA).x;
      dl->AddText(ImVec2(mx - w / 2, cy - r - 2 * scale_ - 0), ImGui::ColorConvertFloat4ToU32(col(segA)), "");
      dl->AddText(ImVec2(x[1] - w / 2, ay), ImGui::ColorConvertFloat4ToU32(col(segA)), capA);
    }
    if (capB[0]) {
      float w = ImGui::CalcTextSize(capB).x;
      dl->AddText(ImVec2(x[3] - w / 2, ay), ImGui::ColorConvertFloat4ToU32(col(segB)), capB);
    }
    ImGui::Dummy(ImVec2(W, H));
  }
  ImGui::Dummy(ImVec2(0, 6));

  CardEnd();
  const float pathH = ImGui::GetCursorScreenPos().y - docTop;
  ImGui::Dummy(ImVec2(0, gap));
  // ---- verdict card ----
  Verdict v = s.verdict;
  const char* vk = VerdictKey(v);
  ImVec4 vc = (v == Verdict::Healthy) ? t.good
              : (v == Verdict::LocalWifi || v == Verdict::LocalWired || v == Verdict::RouterOrIsp) ? t.danger
              : (v == Verdict::None || v == Verdict::TooShort) ? t.dim : warn;
  CardBegin("##docverdict", ImVec2(availW, std::max(120 * scale_, availH - pathH - gap)), t, scale_, false, vc,
            0.10f);
  std::string tk = std::string(vk) + "_t", dk = std::string(vk) + "_d";
  ImGui::PushStyleColor(ImGuiCol_Text, vc);
  SetSize(20.f / 15.f);
  TxtWrap(Tr(tk.c_str(), lang));
  SetSize(1.0f);
  ImGui::PopStyleColor();
  TxtWrap(Tr(dk.c_str(), lang));
  if (s.done) {
    ImGui::Dummy(ImVec2(0, 4));
    const char* ctx = st_->driverOff || st_->lightMode || !st_->engineOk ? "doc_ctx_off"
                      : (pg || st_->eng->blockedApps() + st_->eng->throttledApps() > 0) ? "doc_ctx_on" : "doc_ctx_idle";
    TxtBody(Tr(ctx, lang));
  }
  ImGui::Dummy(ImVec2(0, 2));
  TxtBody(Tr("doc_footer", lang));
  ImGui::Dummy(ImVec2(0, 6));
  // ---- numbers ----
  if (hasData) {
    if (ImGui::BeginTable("##doctbl", 4, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch, 2.4f);
      ImGui::TableSetupColumn("b");
      ImGui::TableSetupColumn("c");
      ImGui::TableSetupColumn("d");
      const DoctorTarget* rows[3] = {&in.gw, &in.net[0], &in.net[1]};
      const char* rk[3] = {"doc_r_router", "doc_r_cf", "doc_r_g"};
      ImGui::TableNextRow();
      ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.55f));
      SetSize(13.f / 15.f);
      ImGui::TableSetColumnIndex(1); TxtCell(Tr("doc_col_loss", lang));
      ImGui::TableSetColumnIndex(2); TxtCell(Tr("doc_col_ping", lang));
      ImGui::TableSetColumnIndex(3); TxtCell(Tr("doc_col_jit", lang));
      SetSize(1.0f);
      ImGui::PopStyleColor();
      for (int i = 0; i < 3; i++) {
        if (i == 0 && !in.haveGateway) continue;
        const DoctorTarget& x = *rows[i];
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0); TxtCell(Tr(rk[i], lang));
        char b[40];
        ImGui::TableSetColumnIndex(1);
        bool bad = x.sent >= 20 && x.lossPct() >= 1.5;
        ImGui::PushStyleColor(ImGuiCol_Text, bad ? t.danger : t.text);
        std::snprintf(b, sizeof b, "%.1f%%  (%d/%d)", x.lossPct(), x.lost, x.sent);
        TxtCell(b);
        ImGui::PopStyleColor();
        ImGui::TableSetColumnIndex(2); std::snprintf(b, sizeof b, "%.0f ms", x.avg); TxtCell(b);
        ImGui::TableSetColumnIndex(3); std::snprintf(b, sizeof b, "%.0f ms", x.jitter); TxtCell(b);
      }
      ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, 4));
  }
  CardEnd();

}

void UiRuntime::drawSettings() {
  Config& cfg = *st_->cfg;
  std::unique_lock<std::mutex> lk(cfg.m);
  int lang = cfg.lang;
  int theme = cfg.theme;
  int uiLayout = cfg.uiLayout;
  bool auto_ = cfg.autostart;
  bool osd = cfg.osd;
  bool noDrv = cfg.noDriver;
  bool lightOn = cfg.lightMode;
  bool allowHttp = cfg.vpnAllowHttpMirrors;
  lk.unlock();
  const Theme& t = GetTheme(theme);
  const Tok tk = Tokens(t);
  bool changed = false;
  // The three cards are taller than a short window, so the whole page scrolls.
  const float availW = ImGui::GetContentRegionAvail().x;
  const float edgeX = ImGui::GetWindowContentRegionMax().x;
  const float gap = 8 * scale_;
  // The cards keep the width and the shape they have always had: the full
  // content column, one proportion from card to card.
  const float cardW = availW;
  auto placeCard = [&](float) { return cardW; };
  // The page scrolls as one column. It used to hide a card that did not fit by
  // collapsing its clip rect to nothing while the cursor kept advancing, so
  // sections vanished and the page drifted under the scrollbar. That is gone:
  // every card is drawn in full and the scroll shows it.
  // The same card About shows: the version on this PC, whether a check is
  // running, and what a newer version would change. It is the first thing on
  // this page because the rail's update row lands here, so the control is where
  // that row says it is.
  {
    drawUpdateCard(placeCard(360), t, lang);
  }
  // The page has more to say than the window has height, so the vertical
  // rhythm is tighter here: the type is bigger, the air between lines is not.
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 5 * scale_));
  // ---- the one action this page is for -----------------------------------
  // He asked for the most important button to sit in Settings the way POOF
  // does it: one card, one button, no hunting. Game mode is the only action
  // here that changes the network now rather than storing a preference, so it
  // gets the card, and it drives the same engine call the Game Mode page does.
  {
    CardBeginAuto("##setmain", placeCard(360), t, scale_);
    CardTitle(Tr("set_main_t", lang), nullptr, t, scale_);
    TxtWrap(Tr("set_main_d", lang));
    const bool engaged = st_->eng->engaged();
    const std::string det = st_->eng->detectedGame();
    ImGui::Dummy(ImVec2(0, 6 * scale_));
    if (engaged) {
      Pill(Tr("gm_on", lang), Mix(t.card, t.good, 0.40f), t.text);
    } else if (!det.empty()) {
      Pill(Tr("detected", lang), Mix(t.card, t.accent, 0.35f), t.text);
    } else {
      Pill(Tr("no_game", lang), t.cardHi, t.dim);
    }
    // The game name gets its own line and is cut to the card, never run beside
    // the pill: a long executable name beside a pill pushed past the card edge
    // in Arabic, where the name sits to the left of it.
    if (!det.empty()) {
      const float room4 = ImGui::GetContentRegionAvail().x - 2 * scale_;
      std::string shown = RtlText(det);
      while (!shown.empty() && ImGui::CalcTextSize((shown + "...").c_str()).x > room4) PopUtf8(shown);
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      if (gRtl) ItemRight(ImGui::CalcTextSize(shown.c_str()).x);
      Txt(shown.c_str());
      ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 8 * scale_));
    const bool canPress = engaged || !det.empty();
    if (!canPress) ImGui::BeginDisabled();
    const char* btn = engaged ? "set_main_off" : "set_main_on";
    const float bw = ImGui::CalcTextSize(Tr(btn, lang)).x + 40 * scale_;
    const float bx = gRtl ? ImGui::GetWindowContentRegionMax().x - bw : ImGui::GetCursorPosX();
    if (gRtl) ImGui::SetCursorPosX(bx);
    if (PrimaryButton(Lbl(btn, lang, "setmaingo").c_str(), t, bw, scale_)) {
      if (engaged) st_->eng->disengage();
      else st_->eng->engage(det);
    }
    if (!canPress) ImGui::EndDisabled();
    CardEnd();
  }
  const float lookW = placeCard(360);
  CardBeginAuto("##setlook", lookW, t, scale_);
  Txt(Tr("theme", lang));
  // The two glass palettes are named in the interface's own language. The
  // older palettes keep their names: the design did not rename them.
  auto themeName = [&](int i) -> const char* {
    if (i == 0) return Tr("theme_gd", lang);
    if (i == 1) return Tr("theme_gl", lang);
    return GetTheme(i).name;
  };
  // Every theme in one place, and you can see them. The combo hid them behind a
  // click and said nothing about what any of them looks like, which is the
  // whole question someone is asking when they open this card.
  {
    const float sw = 104 * scale_, sh = 46 * scale_, gapS = 8 * scale_;
    const float cellH = sh + 16 * scale_ + gapS;
    const float rowW = ImGui::GetContentRegionAvail().x;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float leftX = origin.x;
    const float rightX = origin.x + rowW;
    int perRow = (int)((rowW + gapS) / (sw + gapS));
    if (perRow < 1) perRow = 1;
    const int rows = (kThemeCount + perRow - 1) / perRow;
    for (int i = 0; i < kThemeCount; i++) {
      const Theme& th = GetTheme(i);
      // Placed by hand rather than by the cursor's flow: in Arabic the second
      // row has to start at the right edge like the first, and SameLine after a
      // right-aligned item has always put the next one past the card's edge.
      const int col = i % perRow, row = i / perRow;
      const float off = (float)col * (sw + gapS);
      const float x = gRtl ? (rightX - off - sw) : (leftX + off);
      ImGui::SetCursorScreenPos(ImVec2(x, origin.y + (float)row * cellH));
      ImGui::PushID(1000 + i);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::InvisibleButton("##swatch", ImVec2(sw, sh + 16 * scale_));
      const bool hov = ImGui::IsItemHovered();
      if (ImGui::IsItemClicked()) {
        theme = i;
        changed = true;
      }
      ImDrawList* dl = ImGui::GetWindowDrawList();
      dl->AddRectFilled(p, ImVec2(p.x + sw, p.y + sh), ImGui::ColorConvertFloat4ToU32(th.card), 10 * scale_);
      dl->AddRectFilled(ImVec2(p.x + 8 * scale_, p.y + sh - 15 * scale_),
                        ImVec2(p.x + 48 * scale_, p.y + sh - 7 * scale_),
                        ImGui::ColorConvertFloat4ToU32(th.accent), 4 * scale_);
      const ImU32 edge = (i == theme) ? ImGui::ColorConvertFloat4ToU32(t.accent)
                                      : ImGui::ColorConvertFloat4ToU32(hov ? Mix(tk.line2, t.accent, 0.5f) : tk.line2);
      dl->AddRect(p, ImVec2(p.x + sw, p.y + sh), edge, 10 * scale_, 0, (i == theme) ? 2.0f : 1.0f);
      const char* nm = themeName(i);
      const ImVec2 ts = ImGui::CalcTextSize(nm);
      dl->AddText(ImVec2(gRtl ? (p.x + sw - ts.x) : p.x, p.y + sh + 2 * scale_),
                  ImGui::ColorConvertFloat4ToU32(i == theme ? t.text : t.dim), nm);
      ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(leftX, origin.y + (float)rows * cellH));
    ImGui::Dummy(ImVec2(0, 0));
  }
  ImGui::Dummy(ImVec2(0, 6));
  Txt(Tr("language", lang));
  const std::string arDisp = ShapeArabicUtf8("العربية");
  std::string arName = arDisp + "###arbtn2";
  // Reading order, starting at the reading edge: English then العربية, which
  // in Arabic puts English at the right. SameLine after a right-aligned button
  // used to put the second one past the card's right edge.
  const char* langLabels[2] = {"English###enbtn2", arName.c_str()};
  const int langHit = ButtonRow(langLabels, 2, ImGui::GetStyle().ItemSpacing.x);
  if (langHit == 0) { lang = 0; changed = true; }
  else if (langHit == 1) { lang = 1; changed = true; }
  ImGui::Dummy(ImVec2(0, 6));
  Txt(Tr("set_layout", lang));
  // A layout choice, not a colour: the compact one runs the rail as icons and
  // hands the width to the page, which is what a small window at 200% needs.
  const std::string layStd = std::string(Tr("lay_std", lang)) + "###laystd";
  const std::string layCmp = std::string(Tr("lay_compact", lang)) + "###laycmp";
  const char* layLabels[2] = {layStd.c_str(), layCmp.c_str()};
  const int layHit = ButtonRow(layLabels, 2, ImGui::GetStyle().ItemSpacing.x);
  if (layHit == 0) { uiLayout = 0; changed = true; }
  else if (layHit == 1) { uiLayout = 1; changed = true; }
  TxtBody(Tr("set_layout_hint", lang));
  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  const float setW = placeCard(620);
  CardBeginAuto("##setstart", setW, t, scale_);
  ImGui::AlignTextToFramePadding();
  if (ToggleRow("##as", &auto_, Tr("autostart", lang), t, scale_)) {
    changed = true;
    SetAutostart(auto_);
  }
  if (ToggleRow("##osd", &osd, Tr("osd", lang), t, scale_)) changed = true;
  if (ToggleRow("##light", &lightOn, Tr("light", lang), t, scale_)) {
    changed = true;
    if (lightOn) noDrv = false;
  }
  TxtBody(Tr("light_hint", lang));
  if (ToggleRow("##nodrv", &noDrv, Tr("nodrv", lang), t, scale_)) {
    changed = true;
    if (noDrv) lightOn = false;
  }
  TxtBody(Tr("nodrv_hint", lang));
  if (ToggleRow("##vpnhttps", &allowHttp, Tr("vpn_http_mirrors", lang), t, scale_)) {
    changed = true;
    relays::SetHttpsOnly(!allowHttp);
  }
  TxtBody(Tr("vpn_http_mirrors_hint", lang));
  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  const float panicW = placeCard(520);
  CardBeginAuto("##setpanic", panicW, t, scale_);
  bool panic = st_->eng->panic();
  if (ToggleRow("##panic", &panic, Tr("panic_btn", lang), t, scale_)) st_->eng->setPanic(panic);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtEnd(Tr("hotkey", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 6));
  TxtBody(Tr("tray_hint", lang));
  CardEnd();
  ImGui::PopStyleVar();
  if (changed) {
    lk.lock();
    cfg.theme = theme;
    cfg.lang = lang;
    cfg.autostart = auto_;
    cfg.osd = osd;
    cfg.noDriver = noDrv;
    cfg.lightMode = lightOn;
    cfg.uiLayout = uiLayout;
    cfg.vpnAllowHttpMirrors = allowHttp;
    cfg.dirty = true;
  }
}

void UiRuntime::drawFeatures() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  // One card holds the whole page, so a short window scrolls instead of
  // squeezing the last feature out of view.
  const float cardW = ImGui::GetContentRegionAvail().x;
  CardBeginAuto("##feat", cardW, t, scale_);
  CardTitle(Tr("feat_head", lang), nullptr, t, scale_);
  TxtBody(Tr("feat_sub", lang));
  for (int i = 1; i <= 9; i++) {
    char tk[16], dk[16];
    std::snprintf(tk, sizeof tk, "feat_%d_t", i);
    std::snprintf(dk, sizeof dk, "feat_%d_d", i);
    RowSep(scale_);
    // Feature titles in the theme accent: the blue accent2 reads off-theme.
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
    Txt(Tr(tk, lang));
    ImGui::PopStyleColor();
    TxtWrap(Tr(dk, lang));
  }
  CardEnd();
}

// ---------------------------------------------------------------- Limits tab
namespace {
std::string BytesText(uint64_t b) {
  char o[48];
  if (b >= 1024ull * 1024 * 1024) std::snprintf(o, sizeof o, "%.1f GB", (double)b / (1024.0 * 1024 * 1024));
  else if (b >= 1024ull * 1024) std::snprintf(o, sizeof o, "%.0f MB", (double)b / (1024.0 * 1024));
  else std::snprintf(o, sizeof o, "%.0f KB", (double)b / 1024.0);
  return o;
}
std::string LowerName(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
// How wide the cluster with this id actually came out on the last frame, so a
// row can reserve the room before it places anything beside it. Zero until the
// first draw.
std::unordered_map<std::string, float> gSegW;
float SegWidth(const char* id) {
  auto it = gSegW.find(id);
  return it == gSegW.end() ? 0.f : it->second;
}
bool SegN(const char* id, int* v, const Theme& t, float scale, const char* const* labels, int n,
          bool quiet, bool selfPlace) {
  bool changed = false;
  ImGui::PushID(id);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4 * scale, 4 * scale));
  // Quiet: an unselected choice is a hairline, not a filled block. Twenty of
  // these stacked down a list of rows have to read as one calm control, and
  // the filled blocks read as twenty separate statements.
  const ImVec4 hair = Mix(t.cardHi, t.text, 0.16f);
  if (quiet) ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
  // The group starts at the reading edge, so in Arabic it sits at the right of
  // the row like every other control on the page. The width it will occupy is
  // measured from what was actually drawn on the previous frame rather than
  // guessed from the font, because a guessed width left a gap that grew with
  // the label.
  if (gRtl && selfPlace) {
    auto it = gSegW.find(id);
    if (it != gSegW.end()) {
      const float maxX = ImGui::GetWindowContentRegionMax().x;
      if (maxX - it->second > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(maxX - it->second);
    }
  }
  const float segStartX = ImGui::GetCursorScreenPos().x;
  // In Arabic the loop draws the group right-to-left, so the last button drawn
  // is the leftmost one. Measuring GetItemRectMax() after the loop therefore
  // returned the width of the leftmost label instead of the whole group, and
  // the next frame placed the group that much too far right - which is how the
  // speed test's three modes ran off the card edge.
  float segMaxX = segStartX;
  for (int k = 0; k < n; k++) {
    // Reading order, not left-to-right: in Arabic Critical is the rightmost of
    // the four, the way the row already runs.
    const int i = gRtl ? n - 1 - k : k;
    if (k) ImGui::SameLine();
    const bool sel = *v == i;
    if (quiet) ImGui::PushStyleColor(ImGuiCol_Border, sel ? t.accent : hair);
    ImGui::PushStyleColor(ImGuiCol_Button,
                          sel ? t.accent : (quiet ? ImVec4(0, 0, 0, 0) : Mix(t.cardHi, t.dim, 0.18f)));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          sel ? t.accent : (quiet ? Mix(t.cardHi, t.text, 0.10f) : Mix(t.cardHi, t.dim, 0.30f)));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, t.accent);
    ImGui::PushStyleColor(ImGuiCol_Text, sel ? ImVec4(1, 1, 1, 1) : (quiet ? t.dim : t.text));
    if (ImGui::Button(labels[i], ImVec2(0, ImGui::GetFrameHeight() * 0.86f))) {
      *v = i;
      changed = true;
    }
    ImGui::PopStyleColor(quiet ? 5 : 4);
    if (ImGui::GetItemRectMax().x > segMaxX) segMaxX = ImGui::GetItemRectMax().x;
  }
  if (gRtl) gSegW[id] = segMaxX - segStartX;
  if (quiet) ImGui::PopStyleVar();
  ImGui::PopStyleVar();
  ImGui::PopID();
  return changed;
}
bool Seg4(const char* id, int* v, const Theme& t, float scale, const char* const labels[4],
          bool quiet = false, bool selfPlace = true) {
  return SegN(id, v, t, scale, labels, 4, quiet, selfPlace);
}
void QuotaBar(double used, double limit, const Theme& t, float w, float h) {
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.dim, 0.25f)),
                    h * 0.5f);
  double frac = limit > 0 ? used / limit : 0;
  if (frac > 1) frac = 1;
  ImVec4 col = t.good;
  if (frac >= 0.98) col = ImVec4(0.86f, 0.32f, 0.30f, 1.0f);
  else if (frac >= 0.90) col = ImVec4(0.90f, 0.55f, 0.22f, 1.0f);
  else if (frac >= 0.75) col = ImVec4(0.88f, 0.72f, 0.28f, 1.0f);
  if (frac > 0)
    dl->AddRectFilled(p, ImVec2(p.x + (float)(w * frac), p.y + h), ImGui::ColorConvertFloat4ToU32(col), h * 0.5f);
  ImGui::Dummy(ImVec2(w, h));
}
}  // namespace
void UiRuntime::drawLimits() {
  Config& cfg = *st_->cfg;
  Backend* eng = st_->eng;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  const float cardW = ImGui::GetContentRegionAvail().x;

  // Four surfaces on one page would squeeze each of them into a column too
  // narrow to hold a rule, so each gets the full width in turn.
  static const char* kPills[4] = {"lim_prio", "lim_quota", "lim_filter", "saver_title"};
  // The three surfaces sit at the reading start and in reading order, so in
  // Arabic they start at the right edge with Priorities rightmost, the way the
  // rail and the command bar already behave.
  {
    const float pw[4] = {BtnW(Tr(kPills[0], lang)), BtnW(Tr(kPills[1], lang)),
                         BtnW(Tr(kPills[2], lang)), BtnW(Tr(kPills[3], lang))};
    const float pg[4] = {8 * scale_, 8 * scale_, 8 * scale_, 0.f};
    const float pmaxX = ImGui::GetWindowContentRegionMax().x;
    const float ptotal = RowW(pw, pg, 4);
    const bool prtl = gRtl;
    const float pstart = prtl ? pmaxX - ptotal : ImGui::GetCursorPosX();
    for (int k = 0; k < 4; k++) {
      const int i = prtl ? 3 - k : k;
      const float x = RowX(pw, pg, 4, i, prtl, pstart, pmaxX);
      if (k == 0) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
      const bool sel = limitsPill_ == i;
      ImGui::PushStyleColor(ImGuiCol_Button, sel ? t.accent : Mix(t.cardHi, t.dim, 0.16f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sel ? t.accent : Mix(t.cardHi, t.dim, 0.28f));
      ImGui::PushStyleColor(ImGuiCol_ButtonActive, t.accent);
      ImGui::PushStyleColor(ImGuiCol_Text, sel ? ImVec4(1, 1, 1, 1) : t.text);
      if (ImGui::Button(Tr(kPills[i], lang), ImVec2(0, 34 * scale_))) limitsPill_ = i;
      ImGui::PopStyleColor(4);
    }
  }
  ImGui::Dummy(ImVec2(0, 10 * scale_));

  if (limitsPill_ == 0) {
    CardBeginAuto("##prio", cardW, t, scale_);
    CardTitle(Tr("lim_prio", lang), nullptr, t, scale_);
    // The capacity belongs to the caption, not floating at the far edge: the
    // sentence has to carry its own number or it reads as a stray phrase.
    char line[128];
    std::snprintf(line, sizeof line, "%s: %.0f / %.0f KB/s", Tr("lim_line", lang), eng->lineDownBps() / 1024.0,
                  eng->lineUpBps() / 1024.0);
    if (!gRtl) {
      MeasureControl(eng, lang, scale_);
      ImGui::SameLine(0, 10 * scale_);
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      Txt(line);
      ImGui::PopStyleColor();
    } else {
      // Mirrored: the caption against the right edge, the button to its left.
      const float maxX = ImGui::GetWindowContentRegionMax().x;
      const float minX = ImGui::GetWindowContentRegionMin().x;
      const float xTxt = maxX - ImGui::CalcTextSize(line).x;
      const float xBtn = xTxt - 10 * scale_ - BtnW(Tr("lim_measure", lang));
      if (xBtn > minX) {
        ImGui::SetCursorPosX(xTxt);
        ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        ImGui::SameLine(xBtn);
        MeasureControl(eng, lang, scale_);
      } else {
        MeasureControl(eng, lang, scale_);
        ImGui::SameLine(0, 10 * scale_);
        ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
      }
    }
    RowSep(scale_);
    auto rows = eng->snapshot();
    std::sort(rows.begin(), rows.end(),
              [](const ProcRow& a, const ProcRow& b) { return a.downBps + a.upBps > b.downBps + b.upBps; });
    static const char* const kLv[4] = {"lvl_crit", "lvl_high", "lvl_norm", "lvl_low"};
    const char* labels[4];
    for (int i = 0; i < 4; i++) labels[i] = Tr(kLv[i], lang);
    int shown = 0;
    for (auto& r : rows) {
      if (IsEssentialName(r.name)) continue;
      if (r.downBps + r.upBps < 256.0 && shown >= 6) continue;
      int lvl = 2;
      {
        std::lock_guard<std::mutex> lk(cfg.m);
        auto it = cfg.prio.find(r.name);
        if (it != cfg.prio.end()) lvl = it->second;
      }
      if (shown++) RowSep(scale_);
      ImGui::PushID(r.name.c_str());
      // A frozen number must never read as a live one: with the service gone
      // this is a dash, not the last rate it managed to send.
      const std::string rateTxt =
          (eng->remote() && !eng->connected()) ? std::string("-") : Rate(r.downBps + r.upBps);
      // The room the four pills need is what they actually measured last frame,
      // not a guess at 74px a pill. The guess was short in Arabic, and the
      // cluster was laid over the name and its rate.
      const float need = SegWidth("lv") > 0 ? SegWidth("lv") : 4 * 74 * scale_ + 12 * scale_;
      const float maxX = ImGui::GetWindowContentRegionMax().x;
      const float minX = ImGui::GetWindowContentRegionMin().x;
      // The four level pills sit at the reading end of the row, which is the
      // left edge in Arabic; the name and its rate stay against the right one.
      const std::string prioName = RtlText(r.name);
      const float pairLeft =
          TxtPairCol(prioName.c_str(), t.text, rateTxt.c_str(), t.dim, 10 * scale_, 12.f / 15.f);
      const bool room = gRtl ? (minX + need + 8 * scale_ <= pairLeft)
                             : (maxX - need > ImGui::GetCursorPosX() + 8);
      if (room) {
        ImGui::SameLine(gRtl ? minX : maxX - need);
      } else {
        // No room beside the name: the pills take their own line at the reading
        // edge rather than being drawn over it.
        ImGui::NewLine();
        ImGui::SetCursorPosX(minX);
      }
      // This row has placed the cluster, so the cluster must not place itself
      // again at the right edge, which is where the name is.
      if (Seg4("lv", &lvl, t, scale_, labels, true, false)) {
        std::lock_guard<std::mutex> lk(cfg.m);
        cfg.prioOn = true;
        if (lvl == 2) cfg.prio.erase(r.name);
        else cfg.prio[r.name] = lvl;
        cfg.dirty = true;
      }
      ImGui::PopID();
    }
    if (!shown) {
      EmptyState(Tr("em_prio_t", lang), Tr("lim_prio_empty", lang), t, scale_);
    }
    RowSep(scale_);
    TxtBody(Tr("lim_prio_note", lang));
    CardEnd();
  } else if (limitsPill_ == 1) {
    CardBeginAuto("##quota", cardW, t, scale_);
    CardTitle(Tr("lim_quota", lang), nullptr, t, scale_);
    auto sts = eng->quotaStatus();
    if (sts.empty()) {
      EmptyState(Tr("em_q_t", lang), Tr("q_empty", lang), t, scale_);
    }
    std::vector<quota::Def> defs;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      defs = cfg.quotas;
    }
    static const char* const kAct[3] = {"q_action_notify", "q_action_throttle", "q_action_block"};
    const char* acts[3] = {Tr(kAct[0], lang), Tr(kAct[1], lang), Tr(kAct[2], lang)};
    for (size_t i = 0; i < defs.size(); i++) {
      quota::Def d = defs[i];
      quota::Status st{};
      for (auto& s : sts)
        if (s.id == d.id) st = s;
      RowSep(scale_);
      ImGui::PushID((int)i);
      // Name and usage on one line, mirrored in Arabic and never run past the
      // card edge: it has to read whole in both directions.
      const std::string ut = BytesText(st.used) + " " + Tr("q_of", lang) + " " + BytesText(st.limit);
      const std::string quotaApp = (d.app == "*") ? Tr("q_machine", lang) : RtlText(d.app);
      TxtPairCol(quotaApp.c_str(), t.text, ut.c_str(), t.dim, 10 * scale_, 12.f / 15.f);
      QuotaBar((double)st.used, (double)st.limit, t, ImGui::GetContentRegionAvail().x, 6 * scale_);
      // The controls mirror with the reading direction, and the amount carries
      // its unit: a bare "0" beside a "Top up" button is a field he has to guess.
      const char* unit = Tr("q_mb", lang);
      SetSize(12.f / 15.f);
      const float wUnit = ImGui::CalcTextSize(unit).x;
      SetSize(1.0f);
      const float qw[5] = {140 * scale_, 90 * scale_, wUnit, BtnW(Tr("q_topup", lang)),
                           BtnW(Tr("q_reset", lang))};
      const float qg[5] = {8 * scale_, 4 * scale_, 6 * scale_, 6 * scale_, 0.f};
      const float qmaxX = ImGui::GetWindowContentRegionMax().x;
      const float qminX = ImGui::GetWindowContentRegionMin().x;
      const float qtotal = RowW(qw, qg, 5);
      const bool qfit = qtotal <= (qmaxX - qminX) + 0.5f;
      const bool qrtl = gRtl && qfit;
      const float qstart = qrtl ? qmaxX - qtotal : ImGui::GetCursorPosX();
      int action = d.action;
      int mb = 0;
      bool started = false;
      auto place = [&](float x) {
        if (!started) { ImGui::SetCursorPosX(x); started = true; }
        else ImGui::SameLine(x);
      };
      // The amount has to be read before the button that spends it: in Arabic
      // the button is drawn first, so the field is submitted before the row.
      if (qrtl) {
        place(RowX(qw, qg, 5, 1, qrtl, qstart, qmaxX));
        ImGui::SetNextItemWidth(90 * scale_);
        ImGui::InputInt("##top", &mb, 0, 0);
      }
      for (int k = 0; k < 5; k++) {
        const int idx = qrtl ? 4 - k : k;
        if (qrtl && idx == 1) continue;
        const float x = RowX(qw, qg, 5, idx, qrtl, qstart, qmaxX);
        place(x);
        switch (idx) {
          case 0:
            ImGui::SetNextItemWidth(140 * scale_);
            if (ImGui::Combo("##act", &action, acts, 3)) {
              std::lock_guard<std::mutex> lk(cfg.m);
              for (auto& q : cfg.quotas)
                if (q.id == d.id) q.action = action;
              cfg.dirty = true;
            }
            break;
          case 1:
            ImGui::SetNextItemWidth(90 * scale_);
            ImGui::InputInt("##top", &mb, 0, 0);
            break;
          case 2:
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
            SetSize(12.f / 15.f);
            ImGui::TextUnformatted(unit);
            SetSize(1.0f);
            ImGui::PopStyleColor();
            break;
          case 3:
            if (ImGui::Button(Tr("q_topup", lang)) && mb > 0) {
              std::lock_guard<std::mutex> lk(cfg.m);
              for (auto& q : cfg.quotas)
                if (q.id == d.id) q.extraBytes += (uint64_t)mb * 1024ull * 1024ull;
              cfg.dirty = true;
            }
            break;
          default:
            if (ImGui::Button(Tr("q_reset", lang))) eng->resetQuota(d.id);
            break;
        }
      }
      ImGui::PopID();
    }
    RowSep(scale_);
    // Same mirroring as the row above, and the amount says its unit.
    const char* aunit = Tr("q_mb", lang);
    SetSize(12.f / 15.f);
    const float awUnit = ImGui::CalcTextSize(aunit).x;
    SetSize(1.0f);
    const float aw[5] = {220 * scale_, 110 * scale_, awUnit, 140 * scale_, BtnW(Tr("q_add", lang))};
    const float ag[5] = {8 * scale_, 8 * scale_, 4 * scale_, 8 * scale_, 0.f};
    const float amaxX = ImGui::GetWindowContentRegionMax().x;
    const float aminX = ImGui::GetWindowContentRegionMin().x;
    const float atotal = RowW(aw, ag, 5);
    const bool afit = atotal <= (amaxX - aminX) + 0.5f;
    const bool artl = gRtl && afit;
    const float astart = artl ? amaxX - atotal : ImGui::GetCursorPosX();
    for (int k = 0; k < 5; k++) {
      const int idx = artl ? 4 - k : k;
      const float x = RowX(aw, ag, 5, idx, artl, astart, amaxX);
      if (k == 0) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
      switch (idx) {
        case 0:
          ImGui::SetNextItemWidth(220 * scale_);
          ImGui::InputTextWithHint("##nqapp", Tr("q_new_app", lang), nqApp_, sizeof nqApp_);
          break;
        case 1:
          ImGui::SetNextItemWidth(110 * scale_);
          ImGui::InputInt("##nqmb", &nqMB_, 0, 0);
          break;
        case 2:
          ImGui::AlignTextToFramePadding();
          ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
          SetSize(12.f / 15.f);
          ImGui::TextUnformatted(aunit);
          SetSize(1.0f);
          ImGui::PopStyleColor();
          break;
        case 3:
          ImGui::SetNextItemWidth(140 * scale_);
          ImGui::Combo("##nqact", &nqAction_, acts, 3);
          break;
        default:
          if (ImGui::Button(Tr("q_add", lang)) && nqApp_[0] && nqMB_ > 0) {
            quota::Def d;
            d.app = nqApp_[0] == '*' ? std::string("*") : LowerName(nqApp_);
            d.limitBytes = (uint64_t)nqMB_ * 1024ull * 1024ull;
            d.period = quota::Monthly;
            d.resetDay = 1;
            d.action = nqAction_;
            d.throttleBps = 64ull * 1024;
            d.id = "q" + d.app + std::to_string((long long)(ImGui::GetTime() * 1000.0));
            std::lock_guard<std::mutex> lk(cfg.m);
            cfg.quotas.push_back(d);
            cfg.dirty = true;
            nqApp_[0] = 0;
          }
          break;
      }
    }
    CardEnd();
  } else if (limitsPill_ == 3) {
    drawSaveMode();
  } else if (limitsPill_ == 2) {
    CardBeginAuto("##filters", cardW, t, scale_);
    CardTitle(Tr("lim_filter", lang), nullptr, t, scale_);
    std::vector<connlimit::Rule> rules;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      rules = cfg.connRules;
    }
    if (rules.empty()) {
      EmptyState(Tr("em_f_t", lang), Tr("f_empty", lang), t, scale_);
    } else {
      TxtBody(Tr("f_order_note", lang));
    }
    int moveFrom = -1, moveTo = -1;
    for (size_t i = 0; i < rules.size(); i++) {
      connlimit::Rule r = rules[i];
      RowSep(scale_);
      ImGui::PushID((int)i);
      // One rule, laid out in the reading direction: the handle that reorders it
      // sits at the reading start, the two rates carry their unit, and the two
      // switches and the delete sit at the reading end.
      const std::string ruleName = RtlText(r.app);
      const char* nameTxt = r.app.empty() ? Tr("f_any", lang) : ruleName.c_str();
      char spec[128];
      if (r.prefixBits) {
        std::snprintf(spec, sizeof spec, "%s/%d  %u  %u  %s", connlimit::ToText(r.remoteV4).c_str(), (int)r.prefixBits,
                      (unsigned)r.remotePort, (unsigned)r.localPort, r.proto == 6 ? "TCP" : r.proto == 17 ? "UDP" : Tr("f_any", lang));
      } else {
        std::snprintf(spec, sizeof spec, "%s  %u  %u  %s", Tr("f_any", lang), (unsigned)r.remotePort,
                      (unsigned)r.localPort, r.proto == 6 ? "TCP" : r.proto == 17 ? "UDP" : Tr("f_any", lang));
      }
      const float tw = ImGui::GetFrameHeight() * 0.78f * 1.85f;
      const float wName = ImGui::CalcTextSize(nameTxt).x;
      SetSize(12.f / 15.f);
      const float wSpec = ImGui::CalcTextSize(spec).x;
      const float wKB = ImGui::CalcTextSize("KB/s").x;
      SetSize(1.0f);
      const float rw[9] = {28 * scale_, wName, wSpec, 70 * scale_, wKB, 70 * scale_, tw, tw, 24 * scale_};
      const float rg[9] = {8 * scale_, 10 * scale_, 10 * scale_, 4 * scale_, 4 * scale_, 6 * scale_,
                           6 * scale_, 6 * scale_, 0.f};
      const float rmaxX = ImGui::GetWindowContentRegionMax().x;
      const float rminX = ImGui::GetWindowContentRegionMin().x;
      const float rtotal = RowW(rw, rg, 9);
      const bool rfit = rtotal <= (rmaxX - rminX) + 0.5f;
      const bool rrtl = gRtl && rfit;
      const float rstart = rrtl ? rmaxX - rtotal : ImGui::GetCursorPosX();
      int dk = (int)(r.downBps / 1024ull), uk = (int)(r.upBps / 1024ull);
      bool ch = false;
      bool blk = r.block, en = r.enabled, del = false;
      for (int k = 0; k < 9; k++) {
        const int idx = rrtl ? 8 - k : k;
        const float x = RowX(rw, rg, 9, idx, rrtl, rstart, rmaxX);
        if (k == 0) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
        switch (idx) {
          case 0:
            ImGui::Button("::", ImVec2(28 * scale_, ImGui::GetFrameHeight() * 0.86f));
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
              int from = (int)i;
              ImGui::SetDragDropPayload("FLRULE", &from, sizeof from);
              ImGui::TextUnformatted(nameTxt);
              ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
              if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("FLRULE")) {
                moveFrom = *(const int*)pl->Data;
                moveTo = (int)i;
              }
              ImGui::EndDragDropTarget();
            }
            break;
          case 1:
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(nameTxt);
            break;
          case 2:
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
            SetSize(12.f / 15.f);
            ImGui::TextUnformatted(spec);
            SetSize(1.0f);
            ImGui::PopStyleColor();
            break;
          case 3:
            ImGui::SetNextItemWidth(70 * scale_);
            if (ImGui::InputInt("##fd", &dk, 0, 0)) ch = true;
            break;
          case 4:
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
            SetSize(12.f / 15.f);
            ImGui::TextUnformatted("KB/s");
            SetSize(1.0f);
            ImGui::PopStyleColor();
            break;
          case 5:
            ImGui::SetNextItemWidth(70 * scale_);
            if (ImGui::InputInt("##fu", &uk, 0, 0)) ch = true;
            break;
          case 6:
            if (Toggle("##fb", &blk, t)) ch = true;
            break;
          case 7:
            if (Toggle("##fe", &en, t)) ch = true;
            break;
          default:
            if (ImGui::Button("x", ImVec2(24 * scale_, ImGui::GetFrameHeight() * 0.86f))) del = true;
            break;
        }
      }
      if (ch) {
        std::lock_guard<std::mutex> lk(cfg.m);
        if (i < cfg.connRules.size()) {
          connlimit::Rule& q = cfg.connRules[i];
          q.downBps = (uint64_t)std::max(0, dk) * 1024ull;
          q.upBps = (uint64_t)std::max(0, uk) * 1024ull;
          q.block = blk;
          q.enabled = en;
        }
        cfg.dirty = true;
      }
      if (del) {
        std::lock_guard<std::mutex> lk(cfg.m);
        if (i < cfg.connRules.size()) cfg.connRules.erase(cfg.connRules.begin() + (long)i);
        cfg.dirty = true;
      }
      ImGui::PopID();
    }
    if (moveFrom >= 0 && moveTo >= 0 && moveFrom != moveTo) {
      std::lock_guard<std::mutex> lk(cfg.m);
      if (connlimit::Move(cfg.connRules, moveFrom, moveTo)) cfg.dirty = true;
    }
    RowSep(scale_);
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    SetSize(12.f / 15.f);
    TxtWrap(Tr("f_fields", lang));
    SetSize(1.0f);
    ImGui::PopStyleColor();
    // One row, one reading order, and a caption over every field: a bare 0 in a
    // box says nothing about which of the five numbers it is. The row mirrors
    // with the language, captions included.
    static const char* const kCap[8] = {"f_app", "f_addr", "f_c_port", "f_c_local",
                                        "f_c_proto", "f_c_down", "f_c_up", "f_block"};
    const float fw[9] = {110 * scale_, 110 * scale_, 50 * scale_, 50 * scale_, 52 * scale_,
                         50 * scale_, 50 * scale_, ImGui::GetFrameHeight() * 0.78f * 1.85f,
                         BtnW(Tr("f_add", lang))};
    const float fg[9] = {6 * scale_, 6 * scale_, 6 * scale_, 6 * scale_, 6 * scale_,
                         6 * scale_, 6 * scale_, 8 * scale_, 0.f};
    const float fmaxX = ImGui::GetWindowContentRegionMax().x;
    const float fminX = ImGui::GetWindowContentRegionMin().x;
    const float ftotal = RowW(fw, fg, 9);
    const bool ffit = ftotal <= (fmaxX - fminX) + 0.5f;
    const bool frtl = gRtl && ffit;
    const float fstart = frtl ? fmaxX - ftotal : ImGui::GetCursorPosX();
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    SetSize(12.f / 15.f);
    for (int k = 0; k < 8; k++) {
      const int idx = frtl ? 7 - k : k;
      const char* cap = Tr(kCap[idx], lang);
      const float cw2 = ImGui::CalcTextSize(cap).x;
      float x = RowX(fw, fg, 9, idx, frtl, fstart, fmaxX);
      if (frtl) x += fw[idx] - cw2;
      if (k == 0) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
      ImGui::TextUnformatted(cap);
    }
    SetSize(1.0f);
    ImGui::PopStyleColor();
    for (int k = 0; k < 9; k++) {
      const int idx = frtl ? 8 - k : k;
      const float x = RowX(fw, fg, 9, idx, frtl, fstart, fmaxX);
      if (k == 0) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
      switch (idx) {
        case 0:
          ImGui::SetNextItemWidth(110 * scale_);
          ImGui::InputTextWithHint("##nrapp", Tr("f_app", lang), nrApp_, sizeof nrApp_);
          break;
        case 1:
          ImGui::SetNextItemWidth(110 * scale_);
          ImGui::InputTextWithHint("##nraddr", "1.2.3.0/24", nrAddr_, sizeof nrAddr_);
          break;
        case 2:
          ImGui::SetNextItemWidth(50 * scale_);
          ImGui::InputInt("##nrport", &nrPort_, 0, 0);
          break;
        case 3:
          ImGui::SetNextItemWidth(50 * scale_);
          ImGui::InputInt("##nrlocal", &nrLocal_, 0, 0);
          break;
        case 4:
          ImGui::SetNextItemWidth(52 * scale_);
          ImGui::InputInt("##nrproto", &nrProto_, 0, 0);
          break;
        case 5:
          ImGui::SetNextItemWidth(50 * scale_);
          ImGui::InputInt("##nrdown", &nrDown_, 0, 0);
          break;
        case 6:
          ImGui::SetNextItemWidth(50 * scale_);
          ImGui::InputInt("##nrup", &nrUp_, 0, 0);
          break;
        case 7:
          Toggle("##nrblk", &nrBlock_, t);
          break;
        default:
          if (ImGui::Button(Tr("f_add", lang))) {
            connlimit::Rule r;
            r.app = LowerName(nrApp_);
            uint32_t a = 0;
            uint8_t bits = 0;
            if (nrAddr_[0] && connlimit::ParseCidr(nrAddr_, a, bits)) {
              r.remoteV4 = a;
              r.prefixBits = bits;
            }
            r.remotePort = (uint16_t)std::clamp(nrPort_, 0, 65535);
            r.localPort = (uint16_t)std::clamp(nrLocal_, 0, 65535);
            r.proto = (uint8_t)std::clamp(nrProto_, 0, 17);
            r.downBps = (uint64_t)std::max(0, nrDown_) * 1024ull;
            r.upBps = (uint64_t)std::max(0, nrUp_) * 1024ull;
            r.block = nrBlock_;
            r.enabled = true;
            std::lock_guard<std::mutex> lk(cfg.m);
            // New rules go to the top: a broad rule above a new narrow one would
            // silently swallow it, and that is exactly what reads as broken.
            cfg.connRules.insert(cfg.connRules.begin(), r);
            cfg.dirty = true;
            nrApp_[0] = 0;
            nrAddr_[0] = 0;
          }
          break;
      }
    }
    RowSep(scale_);
    TxtBody(Tr("f_domain_note", lang));
    CardEnd();
  }
}


// ---------------------------------------------------------------- Save Mode
// Everything that can be limited is held to one low rate, except the program the
// user is working in. The page has to say three things it cannot fake: what is
// being held back right now and at what rate, which program is exempt and why,
// and what Windows will not let it touch.
void UiRuntime::drawSaveMode() {
  Config& cfg = *st_->cfg;
  Backend* eng = st_->eng;
  int lang, theme, level, slow, mode;
  bool on = false;
  std::vector<std::string> keep, ckeep;
  std::string pinned;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
    on = cfg.saverOn;
    slow = cfg.saverSlowKB;
    level = cfg.saverLevel;
    keep = cfg.saverKeep;
    ckeep = cfg.chokeKeep;
    mode = cfg.saverMode == 1 ? 1 : 0;
    pinned = cfg.saverApp;
  }
  const Theme& t = GetTheme(theme);
  const float cardW = ImGui::GetContentRegionAvail().x;
  bool changed = false;

  CardBeginAuto("##saver", cardW, t, scale_);
  CardTitle(Tr("saver_title", lang), nullptr, t, scale_);
  if (ToggleEndRow("##saveron", &on, Tr("saver_lbl", lang), t, scale_)) changed = true;
  if (!on || (mode == 0)) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtWrap(Tr("saver_off_note", lang));
    ImGui::PopStyleColor();
  }

  if (on) {
    RowSep(scale_);
    // Which of the two modes this is. They are not two settings of one dial:
    // one holds everything back to a slow rate and the other gives everything
    // else nothing at all, so the control names the active one and the line
    // under it is written in that mode's own colour. A person must never have
    // to wonder which of the two he is looking at.
    const char* modeLabels[2] = {Tr("saver_soft", lang), Tr("saver_choke", lang)};
    if (SegN("##savermode", &mode, t, scale_, modeLabels, 2, false, true)) changed = true;
    const bool choke = mode == 1;
    if (choke) Pill(Tr("saver_choke_band", lang), Mix(t.card, t.danger, 0.55f), t.text);
    ImGui::PushStyleColor(ImGuiCol_Text, choke ? t.danger : t.text);
    TxtWrap(Tr(choke ? "saver_choke_what" : "saver_soft_what", lang));
    ImGui::PopStyleColor();
    if (choke) {
      // The one control that has to be under his hand while this is on.
      RowSep(scale_);
      // The action button sits at the reading start of the card, so in Arabic it
      // is on the right like every other row there.
      if (gRtl) ItemRight(BtnW(Tr("saver_stop", lang)));
      if (ImGui::Button(Tr("saver_stop", lang))) {
        on = false;
        changed = true;
      }
      // Who is getting through, live and by name: a choke he cannot read is a
      // choke he cannot trust.
      RowSep(scale_);
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      Txt(Tr("saver_through", lang));
      ImGui::PopStyleColor();
      const std::vector<std::string> through = eng->chokeExempt();
      if (through.empty()) {
        TxtBody(Tr("saver_through_none", lang));
      } else {
        for (size_t i = 0; i < through.size(); i++) Txt(RtlText(through[i]).c_str());
      }
      // And how many are getting nothing, counted from the same verdicts the
      // packets are dropped by rather than from a guess.
      char cutLine[200];
      const int cut = eng->chokeCut();
      if (cut > 0) {
        std::snprintf(cutLine, sizeof cutLine, Tr("saver_cut_n", lang), cut);
      } else {
        std::snprintf(cutLine, sizeof cutLine, "%s", Tr("saver_cut_none", lang));
      }
      TxtBody(cutLine);
      // The programs that are getting nothing, by name, each with the one press
      // that lets it through. A count alone tells him something is wrong and
      // leaves him to find out what and where; the name and the press is the
      // whole of "it is blocked, here is the way back".
      if (cut > 0) {
        const std::vector<std::string> cutNames = eng->chokeCutNames();
        int allowIdx = -1;
        for (size_t i = 0; i < cutNames.size() && i < 8; i++) {
          ImGui::PushID((int)i + 7000);
          ImGui::AlignTextToFramePadding();
          Txt(RtlText(cutNames[i]).c_str());
          ImGui::SameLine(ImGui::GetContentRegionAvail().x - 96 * scale_);
          if (ButtonStart(Tr("saver_allow", lang))) allowIdx = (int)i;
          ImGui::PopID();
        }
        if (allowIdx >= 0) {
          ckeep.push_back(cutNames[(size_t)allowIdx]);
          changed = true;
        }
      }
      // The floor, stated: these never lose the network whatever the list says.
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      TxtBody(Tr("saver_floor", lang));
      const int unatt = eng->chokeUnattributed();
      if (unatt > 0) {
        char unLine[220];
        std::snprintf(unLine, sizeof unLine, Tr("saver_unattributed", lang), unatt);
        TxtBody(unLine);
      }
      // The honest limit of what can be read: a tray-only program has no window
      // and no list entry, so it is not detected and can be added by hand.
      TxtBody(Tr("saver_tray_note", lang));
      ImGui::PopStyleColor();
      // The same list control as Soft, over its own set.
      RowSep(scale_);
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      Txt(Tr("saver_keep", lang));
      ImGui::PopStyleColor();
      int rmc = -1;
      for (size_t i = 0; i < ckeep.size(); i++) {
        ImGui::PushID((int)i + 9000);
        ImGui::AlignTextToFramePadding();
        Txt(RtlText(ckeep[i]).c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 96 * scale_);
        if (ImGui::Button(Tr("saver_remove", lang))) rmc = (int)i;
        ImGui::PopID();
      }
      if (rmc >= 0) {
        ckeep.erase(ckeep.begin() + rmc);
        changed = true;
      }
      ImGui::SetNextItemWidth(240 * scale_);
      if (ImGui::BeginCombo("##chokekeepadd", Tr("saver_add", lang))) {
        for (const auto& r : rows_) {
          if (std::find(ckeep.begin(), ckeep.end(), r.name) != ckeep.end()) continue;
          const std::string shownName = RtlText(r.name);
          ImGui::PushID(r.name.c_str());
          if (ImGui::Selectable(shownName.c_str())) {
            ckeep.push_back(r.name);
            changed = true;
          }
          ImGui::PopID();
        }
        ImGui::EndCombo();
      }
    } else {
    // The slow rate, with its own label: the number means nothing on its own.
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("saver_slow_lbl", lang));
    ImGui::PopStyleColor();
    ImGui::SetNextItemWidth(240 * scale_);
    ItemRight(240 * scale_);
    if (ImGui::SliderInt("##saverslow", &slow, 8, 1024, "%d KB/s")) changed = true;

    RowSep(scale_);
    // Who is exempt. The page names it, because an exemption that silently
    // picked the wrong window is worse than none at all.
    const std::string inFront = eng->saverInFront();
    const std::string exempt = pinned.empty() ? inFront : pinned;
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("saver_full_lbl", lang));
    ImGui::PopStyleColor();
    if (!exempt.empty()) {
      char who[200];
      std::snprintf(who, sizeof who, "%s  ·  %s", RtlText(exempt).c_str(),
                    Tr(pinned.empty() ? "saver_in_front" : "saver_pinned", lang));
      Txt(who);
    } else {
      ImGui::PushStyleColor(ImGuiCol_Text, t.accent2);
      TxtBody(Tr("saver_none_front", lang));
      ImGui::PopStyleColor();
    }
    // Which program gets it: the window in front, or one he picks here.
    ImGui::SetNextItemWidth(240 * scale_);
    const std::string pinLabel = pinned.empty() ? Tr("saver_in_front", lang) : RtlText(pinned);
    if (ImGui::BeginCombo("##saverpin", pinLabel.c_str())) {
      if (ImGui::Selectable(Tr("saver_in_front", lang), pinned.empty())) {
        pinned.clear();
        changed = true;
      }
      for (const auto& r : rows_) {
        const std::string shownName = RtlText(r.name);
        ImGui::PushID(r.name.c_str());
        if (ImGui::Selectable(shownName.c_str(), pinned == r.name)) {
          pinned = r.name;
          changed = true;
        }
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    // The three rates the level control stands for, printed rather than
    // described: High is the line, Normal a share of it, Medium below that.
    const uint64_t lineB = (uint64_t)eng->lineDownBps();
    const uint64_t slowB = (uint64_t)std::max(8, slow) * 1024ull;
    char lv0[80], lv1[96], lv2[96];
    std::snprintf(lv0, sizeof lv0, "%s", Tr("saver_lv_high", lang));
    std::snprintf(lv1, sizeof lv1, "%s · %s", Tr("saver_lv_normal", lang),
                  Rate((double)saver::LevelBytes(1, lineB, slowB)).c_str());
    std::snprintf(lv2, sizeof lv2, "%s · %s", Tr("saver_lv_medium", lang),
                  Rate((double)saver::LevelBytes(2, lineB, slowB)).c_str());
    const char* lvLabels[3] = {lv0, lv1, lv2};
    if (SegN("##saverlv", &level, t, scale_, lvLabels, 3, false, true)) changed = true;

    RowSep(scale_);
    // What it is holding back right now, from the engine's own verdict per
    // process rather than from a rate that happens to look small.
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("saver_held", lang));
    ImGui::PopStyleColor();
    int held = 0;
    for (const auto& r : rows_) {
      if (r.saver != 1) continue;
      if (held++) RowSep(scale_);
      // The name at the reading edge and the rate at the far end of the same
      // line, so a column of rates lines up instead of trailing each name.
      TxtPairCol(RtlText(r.name).c_str(), t.text, Rate(r.downBps + r.upBps).c_str(), t.dim, 10 * scale_,
                 12.f / 15.f);
    }
    if (!held) TxtBody(Tr("saver_held_none", lang));

    RowSep(scale_);
    // Programs he wants left alone whatever the window in front is.
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("saver_keep", lang));
    ImGui::PopStyleColor();
    int rm = -1;
    for (size_t i = 0; i < keep.size(); i++) {
      ImGui::PushID((int)i + 7000);
      ImGui::AlignTextToFramePadding();
      Txt(RtlText(keep[i]).c_str());
      ImGui::SameLine(ImGui::GetContentRegionAvail().x - 96 * scale_);
      if (ImGui::Button(Tr("saver_remove", lang))) rm = (int)i;
      ImGui::PopID();
    }
    if (rm >= 0) {
      keep.erase(keep.begin() + rm);
      changed = true;
    }
    ImGui::SetNextItemWidth(240 * scale_);
    if (ImGui::BeginCombo("##saverkeepadd", Tr("saver_add", lang))) {
      for (const auto& r : rows_) {
        if (std::find(keep.begin(), keep.end(), r.name) != keep.end()) continue;
        const std::string shownName = RtlText(r.name);
        ImGui::PushID(r.name.c_str());
        if (ImGui::Selectable(shownName.c_str())) {
          keep.push_back(r.name);
          changed = true;
        }
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }

    }
    RowSep(scale_);
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtBody(Tr("saver_cannot", lang));
    ImGui::PopStyleColor();
    // The Windows Update half, stated as it is: capped while this is on, back to
    // what it was when it stops, or named as refused by Windows.
    const int doState = eng->saverDoState();
    char doLine[320];
    if (doState == 1) std::snprintf(doLine, sizeof doLine, Tr("saver_do_on", lang), (int)eng->saverDoKB());
    else if (doState == 2) std::snprintf(doLine, sizeof doLine, "%s", Tr("saver_do_fail", lang));
    else std::snprintf(doLine, sizeof doLine, "%s", Tr("saver_do_off", lang));
    TxtBody(doLine);
    if (st_->lightMode) TxtBody(Tr("saver_light", lang));
  }
  CardEnd();

  if (changed) {
    std::lock_guard<std::mutex> lk(cfg.m);
    cfg.saverOn = on;
    cfg.saverSlowKB = std::clamp(slow, 8, 1024);
    cfg.saverLevel = std::clamp(level, 0, 2);
    cfg.saverKeep = keep;
    cfg.chokeKeep = ckeep;
    cfg.saverMode = mode == 1 ? 1 : 0;
    cfg.saverApp = pinned;
    cfg.dirty = true;
  }
}

// --------------------------------------------------------------- Speed Test
// Its own page: the line's own numbers, from a run started here. A number
// appears only when a run measured it, and a run that measured nothing says so
// instead of leaving the previous numbers standing as if they were live.
namespace {
// A speedometer, drawn from the number it is given: the arc, the ticks, the
// needle, and the value in the middle. Nothing here invents a reading - the
// caller passes what was measured and the scale that fits it, and the needle
// points at that value and no other.
float GaugeMaxMbps(double mbps) {
  static const double kSteps[] = {10, 25, 50, 100, 200, 300, 500, 750, 1000, 2000, 2500, 5000, 10000};
  const double want = mbps * 1.08;
  for (double s : kSteps)
    if (s >= want) return (float)s;
  return 10000.f;
}
std::string GaugeNumber(double mbps) {
  char b[32];
  if (mbps >= 100) std::snprintf(b, sizeof b, "%.0f", mbps);
  else if (mbps >= 10) std::snprintf(b, sizeof b, "%.1f", mbps);
  else std::snprintf(b, sizeof b, "%.2f", mbps);
  return b;
}
struct GaugeGeom {
  ImVec2 center;
  float radius = 0.f;
};
// Screen position of a value on the arc. 150 degrees is the left end, the sweep
// is 240 degrees through the top, so 30 degrees is the right end.
ImVec2 GaugePoint(const GaugeGeom& g, float t01, float rr) {
  const float a = (150.f + 240.f * t01) * 3.14159265f / 180.f;
  return ImVec2(g.center.x + std::cos(a) * g.radius * rr, g.center.y + std::sin(a) * g.radius * rr);
}
}  // namespace

void UiRuntime::drawSpeedTest() {
  Config& cfg = *st_->cfg;
  Backend* eng = st_->eng;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  const float cardW = ImGui::GetContentRegionAvail().x;
  const bool rtl = lang == 1;

  // The page shows what a run measured, or nothing. The demo states are for the
  // screenshot run only: they stand in for a measurement that has not happened
  // on the machine taking the picture.
  LineTestInfo lt = eng->lineTest();
  if (st_->speedDemo) {
    lt = LineTestInfo{};
    if (st_->speedDemo == 1) {
      lt.phase = 3;
      lt.downBps = 92.4e6 / 8.0;
      lt.upBps = 18.7e6 / 8.0;
      lt.atUnix = (double)std::time(nullptr);
    } else if (st_->speedDemo == 2) {
      lt.phase = 1;
    } else if (st_->speedDemo == 3) {
      lt.phase = 4;
      lt.failCode = 1;
    }
  }
  const bool running = lt.phase == 1 || lt.phase == 2;

  CardBeginAuto("##line", cardW, t, scale_);
  CardTitle(Tr("speedtest", lang), nullptr, t, scale_);

  // One page, not three. The measurement FlowLock runs itself and the router's
  // own test used to be two different pages behind a switch, which meant the
  // thing you were looking for was always the page you were not on. They are
  // here together now: the dial first, the router under it, and the official
  // test kept at the foot where it is reachable but never in the way.
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtWrap(Tr("st_note_here", lang));
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(0, 12 * scale_));

  // ---- the official page, and the result he read off it -------------------
  // Ookla's own test needs their page, their servers and their licence to be
  // called theirs, so FlowLock opens their page in the browser he already has
  // instead of pretending to be it. The number he gets there is his to record,
  // and the card keeps it labelled as the official test.
  auto drawOfficial = [&]() {
    float offDown = 0.f, offUp = 0.f;
    long long offAt = 0;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      offDown = cfg.stOffDownMbps;
      offUp = cfg.stOffUpMbps;
      offAt = cfg.stOffAt;
    }
    static char bufDown[32] = "";
    static char bufUp[32] = "";
    static bool filled = false;
    if (!filled) {
      std::snprintf(bufDown, sizeof bufDown, offDown > 0.f ? "%.1f" : "", (double)offDown);
      std::snprintf(bufUp, sizeof bufUp, offUp > 0.f ? "%.1f" : "", (double)offUp);
      filled = true;
    }
    if (gRtl) ItemRight(ImGui::CalcTextSize(Tr("st_open_official", lang)).x + ImGui::GetStyle().FramePadding.x * 2);
    if (ImGui::Button(Tr("st_open_official", lang)))
      ShellExecuteW(hwnd_, L"open", L"https://www.speedtest.net/", nullptr, nullptr, SW_SHOWNORMAL);
    if (offDown > 0.f) {
      char big[64];
      std::snprintf(big, sizeof big, "%.1f / %.1f", (double)offDown, (double)offUp);
      ImGui::Dummy(ImVec2(0, 10 * scale_));
      SetSize(1.85f);
      if (gRtl) ItemRight(ImGui::CalcTextSize(big).x);
      Txt(big);
      SetSize(1.0f);
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      char when[64] = "";
      if (offAt > 0) {
        const std::time_t tt = (std::time_t)offAt;
        std::tm tmv{};
#if defined(_WIN32)
        localtime_s(&tmv, &tt);
#else
        localtime_r(&tt, &tmv);
#endif
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
      }
      char sub[160];
      std::snprintf(sub, sizeof sub, "%s  ·  %s", Tr("st_official_src", lang), when);
      if (gRtl) ItemRight(ImGui::CalcTextSize(sub).x);
      Txt(sub);
      ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 12 * scale_));
    RowSep(scale_);
    // Two fields, because the page reports two numbers and he is the one who
    // read them. Nothing here guesses a value he did not type.
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("st_record", lang));
    ImGui::PopStyleColor();
    const float fw = 120 * scale_;
    // The row is laid out from the reading edge, and its width is measured from
    // the pieces it actually draws: two fields, two labels, the Save button and
    // the gaps between them. An estimate here pushed Save past the card edge in
    // Arabic.
    const float saveW = ImGui::CalcTextSize(Tr("st_save_result", lang)).x + ImGui::GetStyle().FramePadding.x * 2;
    const float rowW = fw * 2 + ImGui::CalcTextSize(Tr("st_down_short", lang)).x +
                       ImGui::CalcTextSize(Tr("st_up_short", lang)).x + saveW + 36 * scale_;
    if (gRtl) ItemRight(rowW);
    ImGui::SetNextItemWidth(fw);
    ImGui::InputText("##offdown", bufDown, sizeof bufDown, ImGuiInputTextFlags_CharsDecimal);
    ImGui::SameLine(0, 6 * scale_);
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("st_down_short", lang));
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 12 * scale_);
    ImGui::SetNextItemWidth(fw);
    ImGui::InputText("##offup", bufUp, sizeof bufUp, ImGuiInputTextFlags_CharsDecimal);
    ImGui::SameLine(0, 6 * scale_);
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("st_up_short", lang));
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 12 * scale_);
    if (ImGui::Button(Tr("st_save_result", lang))) {
      const float d = (float)std::atof(bufDown);
      const float u = (float)std::atof(bufUp);
      if (d > 0.f || u > 0.f) {
        std::lock_guard<std::mutex> lk(cfg.m);
        cfg.stOffDownMbps = d;
        cfg.stOffUpMbps = u;
        cfg.stOffAt = (long long)std::time(nullptr);
        cfg.dirty = true;
      }
    }
  };

  // ---- the gauge ---------------------------------------------------------
  // The needle follows the measurement while it runs, not only after it lands:
  // a dial that sits at zero for eight seconds and then jumps is not a dial that
  // measures. The running phases publish their live rate, so they are a value.
  const bool live = lt.phase == 1 || lt.phase == 2;
  const bool haveValue = (lt.phase == 3 || live) && (lt.downBps > 0 || lt.upBps > 0);
  // Which of the two numbers the needle points at. Download first, because that
  // is the one a person means by "my speed".
  static int which = 0;
  if (!haveValue) which = 0;
  const double mbps = haveValue ? (which == 0 ? lt.downBps : lt.upBps) * 8.0 / 1e6 : 0.0;
  const float R = std::min(104 * scale_, cardW * 0.26f);
  const float gaugeH = R * 1.80f;
  const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
  // The needle eases to every new sample instead of snapping to it. The engine
  // publishes a reading several times a second, and a needle that jumps at each
  // one of them reads as a fault rather than as a measurement.
  const float rawT01 =
      haveValue ? (float)std::clamp(mbps / (double)GaugeMaxMbps(mbps), 0.0, 1.0) : 0.0f;
  if (haveValue) {
    const float kn = 1.0f - std::exp(-dt / 0.15f);
    stNeedle_ += (rawT01 - stNeedle_) * kn;
    if (std::fabs(rawT01 - stNeedle_) < 0.002f) stNeedle_ = rawT01;
  } else {
    stNeedle_ = 0.0f;
  }
  const float t01 = stNeedle_;
  // A finished run turns the dial into its own result: the three numbers side by
  // side in the space the dial already had, so the page does not jump and the
  // dial is not left sitting there empty.
  {
    const float targetC = (lt.phase == 3) ? 1.0f : 0.0f;
    const float kc = 1.0f - std::exp(-dt / 0.15f);
    stCollapse_ += (targetC - stCollapse_) * kc;
    if (std::fabs(targetC - stCollapse_) < 0.002f) stCollapse_ = targetC;
  }
  const float ease = 1.0f - std::pow(1.0f - stCollapse_, 3.0f);
  // The dial needs a tall slot; the three numbers do not. The slot eases shorter
  // with the crossfade so the card closes up instead of leaving a hole above the
  // numbers, and it never changes in one step.
  const float slotH = gaugeH * (1.0f - 0.30f * ease);
  {
    const float avail = ImGui::GetContentRegionAvail().x;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    // ---- the dial, while there is something for it to point at --------------
    if (ease < 0.999f) {
      const float Rg = R * (1.0f - 0.9f * ease);
      GaugeGeom g;
      g.center = ImVec2(origin.x + avail * 0.5f, origin.y + R * 1.12f);
      g.radius = Rg;
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImU32 colTrack = ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.dim, 0.22f));
      const ImU32 colFill = ImGui::ColorConvertFloat4ToU32(t.accent);
      const ImU32 colTick = ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.dim, 0.55f));
      const ImU32 colText = ImGui::ColorConvertFloat4ToU32(t.dim);
      const float thick = std::max(6.f, Rg * 0.085f);
      // Track as one stroke, then the part of it the reading covers as a second
      // one: segment-by-segment strokes left a scalloped edge.
      const int segs = 96;
      dl->PathClear();
      for (int i = 0; i <= segs; i++) dl->PathLineTo(GaugePoint(g, (float)i / segs, 1.f));
      dl->PathStroke(colTrack, 0, thick);
      if (haveValue && t01 > 0.f) {
        const int lit = std::max(1, (int)std::round(t01 * segs));
        dl->PathClear();
        for (int i = 0; i <= lit; i++) dl->PathLineTo(GaugePoint(g, (float)i / segs, 1.f));
        dl->PathStroke(colFill, 0, thick);
      }
      // Ticks and their labels: five stops, 0 to the scale's own top.
      const float maxMbps = GaugeMaxMbps(mbps);
      for (int i = 0; i <= 4; i++) {
        const float f = (float)i / 4.f;
        dl->AddLine(GaugePoint(g, f, 0.86f), GaugePoint(g, f, 0.96f), colTick, 1.5f);
        char lb[16];
        std::snprintf(lb, sizeof lb, "%d", (int)(maxMbps * f));
        const ImVec2 p = GaugePoint(g, f, 0.72f);
        const ImVec2 ts = ImGui::CalcTextSize(lb);
        dl->AddText(ImVec2(p.x - ts.x * 0.5f, p.y - ts.y * 0.5f), colText, lb);
      }
      // The middle: the number and what it is, or the state of the run.
      const char* midBig = nullptr;
      char bigBuf[32];
      const char* midSmall = nullptr;
      if (haveValue) {
        std::snprintf(bigBuf, sizeof bigBuf, "%s", GaugeNumber(mbps).c_str());
        midBig = bigBuf;
        midSmall = Tr(which == 0 ? "st_download" : "st_upload", lang);
      } else if (running) {
        midSmall = Tr(lt.phase == 2 ? "line_phase_up" : "line_phase_down", lang);
      } else if (lt.phase == 4) {
        midSmall = Tr("line_failed_t", lang);
      } else {
        midSmall = Tr("st_not_measured", lang);
      }
      if (midBig) {
        SetSize(1.85f);
        const ImVec2 ts = ImGui::CalcTextSize(midBig);
        dl->AddText(ImVec2(g.center.x - ts.x * 0.5f, g.center.y - Rg * 0.40f - ts.y * 0.5f),
                    ImGui::ColorConvertFloat4ToU32(t.text), midBig);
        SetSize(1.0f);
        const ImVec2 us = ImGui::CalcTextSize("Mbps");
        dl->AddText(ImVec2(g.center.x - us.x * 0.5f, g.center.y - Rg * 0.02f), colText, "Mbps");
        const ImVec2 ms = ImGui::CalcTextSize(midSmall);
        dl->AddText(ImVec2(g.center.x - ms.x * 0.5f, g.center.y + Rg * 0.26f),
                    ImGui::ColorConvertFloat4ToU32(t.dim), midSmall);
      } else {
        const ImVec2 ts = ImGui::CalcTextSize(midSmall);
        dl->AddText(ImVec2(g.center.x - ts.x * 0.5f, g.center.y - Rg * 0.42f - ts.y * 0.5f),
                    ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.dim, 0.35f)), midSmall);
      }
      // The needle lives in the ring, not across the middle: the number and its
      // unit sit where a hub would be, and a needle drawn from the centre ran
      // straight through the word Mbps.
      if (haveValue) {
        const ImVec2 tip = GaugePoint(g, t01, 0.955f);
        const ImVec2 tail = GaugePoint(g, t01, 0.60f);
        dl->AddLine(tail, tip, ImGui::ColorConvertFloat4ToU32(t.text), std::max(2.5f, Rg * 0.026f));
        dl->AddCircleFilled(tail, std::max(3.f, Rg * 0.026f), ImGui::ColorConvertFloat4ToU32(t.text));
      }
    }
    // ---- and the three numbers, once the run has them ----------------------
    if (ease > 0.001f) {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      char dnum[32], unum[32], pnum[32];
      std::snprintf(dnum, sizeof dnum, "%s", GaugeNumber(lt.downBps * 8.0 / 1e6).c_str());
      std::snprintf(unum, sizeof unum, "%s", GaugeNumber(lt.upBps * 8.0 / 1e6).c_str());
      const double pingNow = eng->pingMs();
      if (pingNow > 0.0) std::snprintf(pnum, sizeof pnum, "%.0f", pingNow);
      else std::snprintf(pnum, sizeof pnum, "-");
      const char* labels[3] = {Tr("st_down_short", lang), Tr("st_up_short", lang), Tr("st_ping", lang)};
      const char* values[3] = {dnum, unum, pnum};
      const char* units[3] = {"Mbps", "Mbps", pingNow > 0.0 ? "ms" : ""};
      const float colW = avail / 3.0f;
      const float midY = origin.y + slotH * 0.52f;
      const float grow = 0.60f + 0.40f * ease;
      for (int i = 0; i < 3; i++) {
        // Reading order: the first column sits on the reading edge, so in Arabic
        // Download is on the right.
        const int slot = gRtl ? (2 - i) : i;
        const float cx = origin.x + colW * ((float)slot + 0.5f);
        SetSize(1.85f * grow);
        const ImVec2 vs = ImGui::CalcTextSize(values[i]);
        dl->AddText(ImVec2(cx - vs.x * 0.5f, midY - vs.y * 0.5f),
                    ImGui::ColorConvertFloat4ToU32(t.text), values[i]);
        SetSize(1.0f);
        const ImVec2 us = ImGui::CalcTextSize(units[i]);
        dl->AddText(ImVec2(cx - us.x * 0.5f, midY + vs.y * 0.42f),
                    ImGui::ColorConvertFloat4ToU32(t.dim), units[i]);
        const ImVec2 ls = ImGui::CalcTextSize(labels[i]);
        dl->AddText(ImVec2(cx - ls.x * 0.5f, midY + vs.y * 0.42f + us.y + 4 * scale_),
                    ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.dim, 0.35f)), labels[i]);
      }
    }
    // The slot is the same height in both states, which is what keeps the page
    // from jumping when a run finishes.
    ImGui::Dummy(ImVec2(avail, slotH));
  }

  // Which number the dial shows, once there are two to choose from: only while
  // the dial is the thing on screen.
  if (haveValue && ease < 0.5f) {
    static const char* const kWhich[2] = {"st_download", "st_upload"};
    const char* labels[2] = {Tr(kWhich[0], lang), Tr(kWhich[1], lang)};
    const float w0 = ImGui::CalcTextSize(labels[0]).x + 24 * scale_;
    const float w1 = ImGui::CalcTextSize(labels[1]).x + 24 * scale_;
    const float total = w0 + w1 + 8 * scale_;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - total) * 0.5f);
    int sel = which;
    if (SegN("##stwhich", &sel, t, scale_, labels, 2, true)) which = sel;
    ImGui::Dummy(ImVec2(0, 8 * scale_));
  }

  // When the run that produced these numbers finished.
  if (lt.phase == 3) {
    char when[32] = "";
    if (lt.atUnix > 0) {
      const std::time_t tt = (std::time_t)lt.atUnix;
      std::tm tmv{};
#if defined(_WIN32)
      localtime_s(&tmv, &tt);
#else
      localtime_r(&tt, &tmv);
#endif
      std::strftime(when, sizeof when, "%H:%M", &tmv);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    const std::string line = std::string(Tr("st_measured_at", lang)) + " " + when;
    if (gRtl) ItemRight(ImGui::CalcTextSize(line.c_str()).x);
    Txt(line.c_str());
    ImGui::PopStyleColor();
  } else if (lt.phase == 4) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtWrap(Tr("line_failed_d", lang));
    ImGui::PopStyleColor();
  } else if (!running && lt.phase == 0) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtWrap(Tr("line_never_d", lang));
    ImGui::PopStyleColor();
  } else if (running) {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtWrap(Tr("line_busy", lang));
    ImGui::PopStyleColor();
  }

  ImGui::Dummy(ImVec2(0, 10 * scale_));
  if (!running) {
    // The one control this page is for, in the middle of the page and in the
    // accent colour: it used to be an ordinary form button in the corner, which
    // is what made the page read as dull. One click runs the whole thing.
    const char* btn = (lt.phase == 3 || lt.phase == 4) ? "line_again" : "line_run";
    const std::string lbl = Lbl(btn, lang, btn);
    const float bw = ImGui::CalcTextSize(lbl.c_str()).x + 64 * scale_;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - bw) * 0.5f);
    if (PrimaryButton(lbl.c_str(), t, bw, scale_)) eng->measureLineNow();
  }

  RowSep(scale_);
  // The endpoint is a setting for the measurement FlowLock runs itself.
  {
    char host[128] = "";
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      std::snprintf(host, sizeof host, "%s", cfg.lineTestHost.c_str());
    }
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("line_endpoint", lang));
    ImGui::PopStyleColor();
    ImGui::SetNextItemWidth(280 * scale_);
    ItemRight(280 * scale_);
    bool hostChanged = false;
    if (ImGui::InputText("##lthost", host, sizeof host)) hostChanged = true;
    if (gRtl) {
      const char* rb = Tr("line_reset_host", lang);
      ItemRight(ImGui::CalcTextSize(rb).x + ImGui::GetStyle().FramePadding.x * 2);
    }
    if (ImGui::Button(Tr("line_reset_host", lang))) {
      std::snprintf(host, sizeof host, "%s", "speed.cloudflare.com");
      hostChanged = true;
    }
    TxtBody(Tr("line_endpoint_hint", lang));
    if (hostChanged) {
      std::lock_guard<std::mutex> lk(cfg.m);
      cfg.lineTestHost = host;
      cfg.dirty = true;
    }
  }
  // The router's own test sits on the same page as the one above it, under its
  // own heading, instead of on a page of its own.
  RowSep(scale_);
  SetSize(1.15f);
  Txt(Tr("st_mode_router", lang));
  SetSize(1.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtWrap(Tr("st_router_hint", lang));
  ImGui::PopStyleColor();
  // Its own heading, because without one the official test's button and fields
  // read as part of the router section above them.
  RowSep(scale_);
  SetSize(1.15f);
  Txt(Tr("st_mode_official", lang));
  SetSize(1.0f);
  drawOfficial();
  CardEnd();
}

// --------------------------------------------------------------- History tab
namespace {
// Both exports land in Downloads, where he will look for them, and the button
// says the full path afterwards so nothing has to be searched for.
std::string ExportDir() {
  const char* up = std::getenv("USERPROFILE");
  std::filesystem::path p = up ? std::filesystem::path(up) / "Downloads" : FlowLockDataDir();
  std::error_code ec;
  std::filesystem::create_directories(p, ec);
  return p.string();
}
std::string VerdictText(stats::Verdict v, int lang) {
  switch (v) {
    case stats::Verdict::Allowed: return Tr("h_v_allowed", lang);
    case stats::Verdict::Blocked: return Tr("h_v_blocked", lang);
    case stats::Verdict::Limited: return Tr("h_v_limited", lang);
    case stats::Verdict::QuotaBlocked: return Tr("h_v_quota", lang);
    case stats::Verdict::GameMode: return Tr("h_v_game", lang);
    case stats::Verdict::Panic: return Tr("h_v_panic", lang);
  }
  return "";
}
ImVec4 VerdictColor(stats::Verdict v, const Theme& t) {
  switch (v) {
    case stats::Verdict::Allowed: return Mix(t.text, t.dim, 0.45f);
    case stats::Verdict::Blocked: return ImVec4(0.86f, 0.36f, 0.34f, 1.0f);
    case stats::Verdict::Limited: return ImVec4(0.90f, 0.68f, 0.28f, 1.0f);
    case stats::Verdict::QuotaBlocked: return ImVec4(0.90f, 0.55f, 0.22f, 1.0f);
    case stats::Verdict::GameMode: return ImVec4(0.40f, 0.72f, 0.52f, 1.0f);
    case stats::Verdict::Panic: return ImVec4(0.80f, 0.45f, 0.80f, 1.0f);
  }
  return t.text;
}
}  // namespace

void UiRuntime::drawHistory() {
  Config& cfg = *st_->cfg;
  Backend* eng = st_->eng;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  const double now = ImGui::GetTime();
  const float cardW = ImGui::GetContentRegionAvail().x;

  // ---- Long-term stats: one bar per day, and the days under it as a table.
  CardBeginAuto("##hist", cardW, t, scale_);
  char meta[128];
  {
    uint64_t td = 0, tu = 0;
    for (auto& d : histDays_) {
      td += d.down;
      tu += d.up;
    }
    std::snprintf(meta, sizeof meta, "%s %s  %s %s", Tr("h_total_down", lang), BytesText(td).c_str(),
                  Tr("h_total_up", lang), BytesText(tu).c_str());
  }
  CardTitle(Tr("h_usage", lang), meta, t, scale_);
  if (now - histAt_ > 2.0 || histAt_ < 0) {
    histAt_ = now;
    histApps_ = eng->historyApps();
    if (histApp_ >= (int)histApps_.size()) histApp_ = 0;
    if (!histApps_.empty()) histDays_ = eng->appHistory(histApps_[(size_t)histApp_]);
    else histDays_.clear();
  }
  if (histApps_.empty()) {
    EmptyState(Tr("em_h_t", lang), Tr("h_empty", lang), t, scale_);
  } else {
    std::string cur = histApps_[(size_t)histApp_];
    ImGui::SetNextItemWidth(240 * scale_);
    // In Arabic the picker sits at the reading start with its button to the left.
    const bool hRoom = gRtl && (ImGui::GetWindowContentRegionMax().x - 240 * scale_ >
                                ImGui::GetWindowContentRegionMin().x);
    if (hRoom) ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 240 * scale_);
    if (ImGui::BeginCombo("##happ", cur.c_str())) {
      for (size_t i = 0; i < histApps_.size(); i++) {
        if (ImGui::Selectable(histApps_[i].c_str(), (int)i == histApp_)) {
          histApp_ = (int)i;
          histAt_ = -1;
        }
      }
      ImGui::EndCombo();
    }
    if (hRoom) {
      const float xBtn = ImGui::GetWindowContentRegionMax().x - 240 * scale_ - 10 * scale_ -
                         BtnW(Tr("h_export", lang));
      if (xBtn > ImGui::GetWindowContentRegionMin().x) ImGui::SameLine(xBtn);
      else ImGui::SameLine(0, 10 * scale_);
    } else {
      ImGui::SameLine(0, 10 * scale_);
    }
    if (ImGui::Button(Tr("h_export", lang))) {
      // The facade writes both files: locally when the window owns the engine,
      // through the service when the service does, since the window cannot read
      // the service's data itself.
      std::string err;
      exportOk_ = eng->exportTo(ExportDir(), err);
      exportErr_ = err;
      ImGui::OpenPopup("##hexp");
    }
    if (ImGui::BeginPopup("##hexp")) {
      const std::string msg = exportOk_ ? (std::string(Tr("h_export_done", lang)) + "\n" + ExportDir())
                                        : (std::string(Tr("h_export_failed", lang)) + "\n" + exportErr_);
      ImGui::TextUnformatted(msg.c_str());
      ImGui::EndPopup();
    }
    RowSep(scale_);
    // Bars: the last 14 days, tallest scaled to the window so a quiet week
    // still reads as a shape instead of a flat line.
    if (!histDays_.empty()) {
      uint64_t peak = 1;
      for (auto& d : histDays_)
        if (d.down + d.up > peak) peak = d.down + d.up;
      const float h = 92 * scale_;
      ImVec2 p = ImGui::GetCursorScreenPos();
      const float availW = ImGui::GetContentRegionAvail().x;
      const int n = (int)histDays_.size();
      // A week of days fills the width; one day alone gets a bar the width of a
      // day, not a solid block that reads as a chart with no data in it.
      const float bw = std::min((availW - (n - 1) * 4 * scale_) / (float)n, 56 * scale_);
      ImDrawList* dl = ImGui::GetWindowDrawList();
      for (int i = 0; i < n; i++) {
        const stats::Day& d = histDays_[(size_t)i];
        const float bh = h * (float)((double)(d.down + d.up) / (double)peak);
        float x = p.x + i * (bw + 4 * scale_);
        dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + bw, p.y + h),
                          ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.dim, 0.16f)), 3 * scale_);
        if (bh > 0.5f)
          dl->AddRectFilled(ImVec2(x, p.y + h - bh), ImVec2(x + bw, p.y + h),
                            ImGui::ColorConvertFloat4ToU32(Mix(t.accent, t.card, 0.25f)), 3 * scale_);
      }
      ImGui::Dummy(ImVec2(availW, h));
      ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.55f));
      SetSize(13.f / 15.f);
      Txt(histDays_.size() > 1
                                 ? (stats::DayText(histDays_.front().day) + "  ..  " + stats::DayText(histDays_.back().day)).c_str()
                                 : stats::DayText(histDays_.back().day).c_str());
      SetSize(1.0f);
      ImGui::PopStyleColor();
    }
    RowSep(scale_);
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    // Three columns that mirror with the reading direction: the day is the
    // first column, so in Arabic it sits against the right edge and the two
    // totals step left from it, each against the same edge as its header.
    const float colDay = gRtl ? maxX : 0.f;
    const float colDown = gRtl ? maxX * 0.55f : maxX * 0.45f;
    const float colUp = gRtl ? maxX * 0.38f : maxX * 0.62f;
    auto cellAt = [&](const char* txt, float anchor, bool first) {
      const float w = ImGui::CalcTextSize(txt).x;
      const float x = gRtl ? anchor - w : anchor;
      if (first) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
      ImGui::TextUnformatted(txt);
    };
    ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.55f));
    SetSize(13.f / 15.f);
    cellAt(Tr("h_date", lang), colDay, true);
    cellAt(Tr("h_down", lang), colDown, false);
    cellAt(Tr("h_up", lang), colUp, false);
    SetSize(1.0f);
    ImGui::PopStyleColor();
    for (size_t i = histDays_.size(); i > 0; i--) {
      const stats::Day& d = histDays_[i - 1];
      RowSep(scale_);
      cellAt(stats::DayText(d.day).c_str(), colDay, true);
      cellAt(BytesText(d.down).c_str(), colDown, false);
      cellAt(BytesText(d.up).c_str(), colUp, false);
    }
  }
  CardEnd();

  ImGui::Dummy(ImVec2(0, 12 * scale_));

  // ---- Connection log: what happened, why, and which rule decided it.
  CardBeginAuto("##conn", cardW, t, scale_);
  char cmeta[64];
  std::snprintf(cmeta, sizeof cmeta, "%d", (int)connRows_.size());
  CardTitle(Tr("h_conn", lang), cmeta, t, scale_);
  if (now - connAt_ > 1.5 || connAt_ < 0) {
    connAt_ = now;
    connRows_ = eng->recentConnections(300);
  }
  static const char* const kFilters[7] = {"h_all_decisions", "h_v_allowed", "h_v_blocked", "h_v_limited",
                                          "h_v_quota", "h_v_game", "h_v_panic"};
  const char* fitems[7];
  for (int i = 0; i < 7; i++) fitems[i] = Tr(kFilters[i], lang);
  ImGui::SetNextItemWidth(180 * scale_);
  const bool cRoom = gRtl && (ImGui::GetWindowContentRegionMax().x - 180 * scale_ >
                              ImGui::GetWindowContentRegionMin().x);
  if (cRoom) ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 180 * scale_);
  ImGui::Combo("##cfilter", &connFilter_, fitems, 7);
  if (cRoom) {
    const float xBtn = ImGui::GetWindowContentRegionMax().x - 180 * scale_ - 10 * scale_ -
                       BtnW(Tr("h_export_conn", lang));
    if (xBtn > ImGui::GetWindowContentRegionMin().x) ImGui::SameLine(xBtn);
    else ImGui::SameLine(0, 10 * scale_);
  } else {
    ImGui::SameLine(0, 10 * scale_);
  }
  if (ImGui::Button(Tr("h_export_conn", lang))) {
    std::string err;
    exportOk_ = eng->exportTo(ExportDir(), err);
    exportErr_ = err;
    ImGui::OpenPopup("##cexp");
  }
  if (ImGui::BeginPopup("##cexp")) {
    const std::string msg = exportOk_ ? (std::string(Tr("h_export_done", lang)) + "\n" + ExportDir())
                                      : (std::string(Tr("h_export_failed", lang)) + "\n" + exportErr_);
    ImGui::TextUnformatted(msg.c_str());
    ImGui::EndPopup();
  }
  RowSep(scale_);
  int shown = 0;
  if (connRows_.empty()) {
    TxtBody(Tr("h_conn_empty", lang));
  }
  for (size_t i = 0; i < connRows_.size(); i++) {
    const stats::Entry& e = connRows_[i];
    if (connFilter_ > 0 && (int)e.verdict != connFilter_ - 1) continue;
    if (shown >= 120) break;
    if (shown++) RowSep(scale_);
    char when[24];
    {
      struct tm tmv {};
      time_t tt = (time_t)e.ts;
      localtime_s(&tmv, &tt);
      std::snprintf(when, sizeof when, "%02d:%02d:%02d", tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    }
    // Five pieces on one line, in reading order: the time at the reading start,
    // then the app, where it went, what was decided and by which rule. In
    // Arabic the same row runs right to left.
    const std::string logApp = e.app.empty() ? std::string("-") : RtlText(e.app);
    const char* appTxt = logApp.c_str();
    std::string rem = e.remote.empty() ? std::string("-") : e.remote;
    if (e.remotePort) rem += ":" + std::to_string(e.remotePort);
    const std::string verdictTxt = VerdictText(e.verdict, lang);
    const std::string logRule = e.rule.empty() ? std::string("-") : RtlText(e.rule);
    const char* ruleTxt = logRule.c_str();
    SetSize(12.f / 15.f);
    float lw[5] = {ImGui::CalcTextSize(when).x, 0.f, ImGui::CalcTextSize(rem.c_str()).x,
                   ImGui::CalcTextSize(verdictTxt.c_str()).x, ImGui::CalcTextSize(ruleTxt).x};
    SetSize(1.0f);
    lw[1] = ImGui::CalcTextSize(appTxt).x;
    const float lg[5] = {8 * scale_, 8 * scale_, 8 * scale_, 8 * scale_, 0.f};
    const float lmaxX = ImGui::GetWindowContentRegionMax().x;
    const float lminX = ImGui::GetWindowContentRegionMin().x;
    const float ltotal = RowW(lw, lg, 5);
    const bool lfit = ltotal <= (lmaxX - lminX) + 0.5f;
    const bool lrtl = gRtl && lfit;
    const float lstart = lrtl ? lmaxX - ltotal : ImGui::GetCursorPosX();
    for (int k = 0; k < 5; k++) {
      const int idx = lrtl ? 4 - k : k;
      const float x = RowX(lw, lg, 5, idx, lrtl, lstart, lmaxX);
      if (k == 0) ImGui::SetCursorPosX(x); else ImGui::SameLine(x);
      switch (idx) {
        case 0:
          ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
          SetSize(12.f / 15.f);
          ImGui::TextUnformatted(when);
          SetSize(1.0f);
          ImGui::PopStyleColor();
          break;
        case 1:
          ImGui::TextUnformatted(appTxt);
          break;
        case 2:
          ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
          SetSize(12.f / 15.f);
          ImGui::TextUnformatted(rem.c_str());
          SetSize(1.0f);
          ImGui::PopStyleColor();
          break;
        case 3:
          ImGui::PushStyleColor(ImGuiCol_Text, VerdictColor(e.verdict, t));
          SetSize(12.f / 15.f);
          ImGui::TextUnformatted(verdictTxt.c_str());
          SetSize(1.0f);
          ImGui::PopStyleColor();
          break;
        default:
          ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
          SetSize(12.f / 15.f);
          ImGui::TextUnformatted(ruleTxt);
          SetSize(1.0f);
          ImGui::PopStyleColor();
          break;
      }
    }
  }
  CardEnd();
}

// One card, two places: About has carried the update state since the updater
// landed, and Settings shows the same card so the check is where he looks for
// settings. Both draw this, so they can never disagree.
void UiRuntime::drawUpdateCard(float w, const Theme& t, int lang) {
  CardBeginAuto("##updcard", w, t, scale_);
  CardTitle(Tr("upd_head", lang), nullptr, t, scale_);
  updater::Ui u = updater::GetUi();
  // The screenshot tour has no feed to check, so it asks for the state it wants
  // to photograph instead of waiting for a real update to exist.
  if (st_->updDemo == 1 && u.phase != updater::Phase::Ready) {
    u.phase = updater::Phase::Ready;
    u.version = "2.0.4";
    u.size = 1606477;
    u.appOnly = true;
  }
  auto fill = [](const char* fmt, const std::string& value) {
    std::string out = fmt ? fmt : "";
    const size_t at = out.find("%s");
    if (at == std::string::npos) return out + " " + value;
    return out.substr(0, at) + value + out.substr(at + 2);
  };
  // The version on this PC is always on the card, whatever the check says: it
  // is the first thing anyone wants from an update screen.
  {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(fill(Tr("upd_current", lang), u.current.empty() ? std::string(FLOWLOCK_VERSION) : u.current).c_str());
    ImGui::PopStyleColor();
  }
  char mb[64];
  std::snprintf(mb, sizeof mb, "%.1f MB", u.size / 1048576.0);
  if (u.phase == updater::Phase::Ready) {
    Pill(fill(Tr("upd_ready", lang), u.version).c_str(), Mix(t.card, t.accent, 0.35f), t.text);
    ImGui::Dummy(ImVec2(0, 6));
    Txt(fill(Tr("upd_size_fmt", lang), mb).c_str());
    TxtBody(Tr(u.appOnly ? "upd_app_note" : "upd_installer_note", lang));
    // What changed, when the feed carries it. Plain text, never markup: it
    // comes off the network, and it is shown as the release wrote it.
    if (!u.notes.empty()) {
      ImGui::Dummy(ImVec2(0, 6));
      Txt(Tr("upd_changes", lang));
      ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.35f));
      TxtWrap(u.notes.c_str());
      ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 6));
    if (ButtonStart(Lbl("upd_install", lang, "updinst").c_str())) updater::StartInstall();
  } else if (u.phase == updater::Phase::Downloading) {
    Txt(fill(Tr("upd_ready", lang), u.version).c_str());
    char ov[96];
    std::snprintf(ov, sizeof ov, "%.1f / %.1f MB", u.got / 1048576.0, u.size / 1048576.0);
    const float frac = u.size > 0 ? (float)((double)u.got / (double)u.size) : 0.f;
    ImGui::ProgressBar(frac, ImVec2(-1, 0), ov);
  } else if (u.phase == updater::Phase::Installing) {
    Txt(Tr("upd_installing", lang));
  } else if (u.phase == updater::Phase::Checking) {
    Txt(Tr("upd_checking", lang));
  } else if (u.phase == updater::Phase::Failed) {
    Pill(Tr("upd_failed", lang), Mix(t.card, ImVec4(0.85f, 0.35f, 0.30f, 1.0f), 0.35f), t.text);
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtWrap(Tr("upd_failed_keep", lang));
    if (!u.error.empty()) TxtWrap(u.error.c_str());
    ImGui::PopStyleColor();
  } else if (u.phase == updater::Phase::CheckFailed) {
    Pill(Tr("upd_check_failed", lang), Mix(t.card, t.accent2, 0.25f), t.text);
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    TxtWrap(Tr("upd_check_failed_hint", lang));
    if (!u.error.empty()) TxtWrap(u.error.c_str());
    ImGui::PopStyleColor();
  } else if (u.phase == updater::Phase::Installed) {
    Txt(fill(Tr("upd_installed", lang), u.version).c_str());
  } else if (u.phase == updater::Phase::UpToDate) {
    Txt(Tr("upd_uptodate", lang));
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    Txt(Tr("upd_idle", lang));
    ImGui::PopStyleColor();
  }
  const bool busy = u.phase == updater::Phase::Checking || u.phase == updater::Phase::Downloading ||
                    u.phase == updater::Phase::Installing;
  if (!busy) {
    ImGui::Dummy(ImVec2(0, 6));
    if (ButtonStart(Lbl("upd_check", lang, "updcheck").c_str())) updater::StartCheck(true);
  }
  CardEnd();
}

void UiRuntime::drawAbout() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  const float cardW = ImGui::GetContentRegionAvail().x;
  const float gap = 12 * scale_;
  CardBeginAuto("##aboutbrand", cardW, t, scale_);
  ImVec2 p = ImGui::GetCursorScreenPos();
  float s = 108 * scale_;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), IM_COL32(17, 17, 20, 255), 26 * scale_);
  ImVec2 c(p.x + s * 0.5f, p.y + s * 0.5f);
  dl->AddCircleFilled(c, s * 0.33f, IM_COL32(255, 140, 50, 255), 48);
  // A lightning bolt is a concave hexagon; AddConvexPolyFilled mis-renders
  // concave shapes (the "strange" logo). Draw it as two convex quads instead.
  ImVec2 bA{c.x + s * 0.05f, c.y - s * 0.24f}, bB{c.x - s * 0.15f, c.y + s * 0.03f},
         bC{c.x - s * 0.01f, c.y + s * 0.03f}, bD{c.x - s * 0.06f, c.y + s * 0.24f},
         bE{c.x + s * 0.15f, c.y - s * 0.05f}, bF{c.x + s * 0.01f, c.y - s * 0.05f};
  ImVec2 q1[4] = {bA, bB, bC, bF};
  ImVec2 q2[4] = {bC, bD, bE, bF};
  dl->AddConvexPolyFilled(q1, 4, IM_COL32(17, 17, 20, 255));
  dl->AddConvexPolyFilled(q2, 4, IM_COL32(17, 17, 20, 255));
  ImGui::Dummy(ImVec2(s, s));
  ImGui::SameLine(0, 24 * scale_);
  ImGui::BeginGroup();
  SetSize(20.f / 15.f);
  ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
  Txt("FlowLock");
  ImGui::PopStyleColor();
  SetSize(1.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.55f));
  Txt(Tr("about_by", lang));
  Txt(Tr("about_tag", lang));
  char ver[64];
  std::snprintf(ver, sizeof ver, "%s %s (%s)", Tr("version", lang), FLOWLOCK_VERSION, FLOWLOCK_BUILD);
  Txt(ver);
  ImGui::PopStyleColor();
  ImGui::EndGroup();
  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  CardBeginAuto("##abouttext", cardW, t, scale_);
  TxtWrap(Tr("about_desc", lang));
  ImGui::Dummy(ImVec2(0, 6 * scale_));
  TxtBody(Tr("about_engine", lang));
  TxtBody(Tr("about_license", lang));
  TxtBody(Tr("about_keys", lang));
  TxtBody(Tr("about_thanks", lang));
  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  CardBeginAuto("##aboutlinks", cardW, t, scale_);
  CardTitle(Tr("support_title", lang), nullptr, t, scale_);
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  Txt(Tr("about_repo", lang));
  ImGui::PopStyleColor();
  // The link gets its own line, laid out from the reading edge. Beside the
  // label it ran off the card in Arabic, where the same-line chain pushed the
  // address and the copy button past the edge and clipped the address.
  {
    const char* url = "github.com/Abdelrhman41620/FlowLock";
    const float urlW = ImGui::CalcTextSize(url).x;
    const char* copyLab = "copy###copyrepo";
    const float copyW = ImGui::CalcTextSize("copy").x + ImGui::GetStyle().FramePadding.x * 2;
    if (gRtl) ItemRight(urlW + 10 * scale_ + copyW);
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent);
    Txt(url);
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 10 * scale_);
    if (ImGui::SmallButton(copyLab)) ImGui::SetClipboardText("https://github.com/Abdelrhman41620/FlowLock");
  }
  ImGui::Dummy(ImVec2(0, 8 * scale_));
  TxtBody(Tr("support_hint", lang));
  if (ImGui::Button(Lbl("support_whatsapp", lang, "wa").c_str()))
    ShellExecuteW(hwnd_, L"open", L"https://wa.me/201013881428", nullptr, nullptr, SW_SHOWNORMAL);
  ImGui::SameLine();
  if (ImGui::Button(Lbl("support_email", lang, "em").c_str()))
    ShellExecuteW(hwnd_, L"open", L"mailto:vyron.tvn@gmail.com", nullptr, nullptr, SW_SHOWNORMAL);
  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  ImGui::Dummy(ImVec2(0, gap));
  drawUpdateCard(cardW, t, lang);
}

void UiRuntime::drawVpn() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  // The page scrolls inside the shell like every other tab, so the buttons at
  // the bottom are reachable in a short window.
  const float cardW = ImGui::GetContentRegionAvail().x;
  relays::Tick();  // the 30-minute refresh of the country list
  vpn::State state = vpn::GetState();
  // CI preview only: lets the screenshot tour show the ready/connecting/
  // connected faces of the tab before any provider is wired in.
  if (st_->vpnDemo > 0) state = (vpn::State)st_->vpnDemo;

  CardTitle(Tr("vpn", lang), nullptr, t, scale_);

  // What the VPN is and what it does, in the same card the other tabs use.
  CardBeginAuto("##vpnwhat", cardW, t, scale_);
  TxtWrap(Tr("vpn_desc", lang));
  ImGui::Dummy(ImVec2(0, 2));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtWrap(Tr("vpn_how", lang));
  ImGui::Dummy(ImVec2(0, 2));
  TxtWrap(Tr("vpn_limits", lang));
  ImGui::PopStyleColor();
  CardEnd();

  ImGui::Dummy(ImVec2(0, 10));

  // Transport. Two ways to the same relay: L2TP, which is Windows' own dialler
  // and needs the line to allow IPsec and UDP 500/4500, and OpenVPN over TCP 443,
  // which looks like an ordinary HTTPS session to the network and gets through
  // lines that block L2TP. The choice takes effect on the next Start, never in
  // the middle of a connect.
  {
    bool modeOvpn = false;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      modeOvpn = cfg.vpnMode == "ovpn";
    }
    CardBeginAuto("##vpnmode", cardW, t, scale_);
    Txt(Tr("vpn_mode", lang));
    ImGui::Dummy(ImVec2(0, 2));
    const char* modeLabels[2] = {Tr("vpn_mode_l2tp", lang), Tr("vpn_mode_ovpn", lang)};
    const int modeHit = ButtonRow(modeLabels, 2, ImGui::GetStyle().ItemSpacing.x);
    if (modeHit == 0 || modeHit == 1) {
      const bool wantOvpn = (modeHit == 1);
      if (wantOvpn != modeOvpn) {
        modeOvpn = wantOvpn;
        std::lock_guard<std::mutex> lk(cfg.m);
        cfg.vpnMode = modeOvpn ? "ovpn" : "l2tp";
        cfg.dirty = true;
        vpn::SetMode(cfg.vpnMode);
      }
    }
    ImGui::Dummy(ImVec2(0, 2));
    TxtBody(Tr(modeOvpn ? "vpn_mode_ovpn_note" : "vpn_mode_l2tp_note", lang));
    CardEnd();
    ImGui::Dummy(ImVec2(0, 10));
  }

  // The exit, its state and the button that uses it are one pane: drawn on the
  // bare stage they read as loose controls under the two cards above.
  CardBeginAuto("##vpngo", cardW, t, scale_);
  // Exit picker: one row per country that has a relay right now, each with its
  // flag and its relay count. Flags are drawn, not emoji: Windows shows the two
  // letters for a flag emoji and ImGui's font has no flag glyphs at all.
  ImGui::AlignTextToFramePadding();
  // In Arabic the field sits at the far end and the label against the right
  // edge, so the label is drawn after the field instead of before it.
  if (!gRtl) {
    Txt(Tr("vpn_location", lang));
    ImGui::SameLine(0, 14 * scale_);
  }

  const relays::Snapshot rs = relays::Current();
  const std::string selCode = relays::SelectedCode();
  relays::Country selCountry;
  const bool haveSel = relays::FindSelected(&selCountry);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float flagW = 24 * scale_;
  const float flagH = flagW * 2.0f / 3.0f;
  const float rowH = 30 * scale_;
  const float lineH = ImGui::GetTextLineHeight();

  const float boxW = 260 * scale_;
  const float boxH = 34 * scale_;
  // In Arabic the words that name this field hold the reading edge and the box
  // sits beside them. Drawn from the plain cursor the box landed at the card's
  // far left with its label alone at the right, which read as two unrelated
  // things on one line.
  if (gRtl) {
    const float lw = ImGui::CalcTextSize(Tr("vpn_location", lang)).x;
    const float maxX = ImGui::GetWindowContentRegionMax().x;
    const float bx = maxX - lw - 14 * scale_ - boxW;
    if (bx > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(bx);
  }
  const ImVec2 boxPos = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("##vpnlocbox", ImVec2(boxW, boxH));
  const bool boxHover = ImGui::IsItemHovered();
  const ImVec2 boxEnd(boxPos.x + boxW, boxPos.y + boxH);
  dl->AddRectFilled(boxPos, boxEnd, ImGui::GetColorU32(boxHover ? t.cardHi : t.card), 8 * scale_);
  dl->AddRect(boxPos, boxEnd, ImGui::GetColorU32(ImVec4(t.dim.x, t.dim.y, t.dim.z, 0.28f)),
              8 * scale_);
  const float midY = boxPos.y + boxH * 0.5f;
  float textX = boxPos.x + 12 * scale_;
  if (haveSel) {
    DrawFlag(dl, ImVec2(textX, midY - flagH * 0.5f), flagW, selCountry.code.c_str());
    textX += flagW + 10 * scale_;
  }
  // The Arabic UI names the country in Arabic when there is a name for it.
  std::string selName;
  if (haveSel) {
    selName = (lang == 1) ? vpngate::NameArabic(selCountry.code) : std::string();
    if (!selName.empty()) selName = ShapeArabicUtf8(selName);
    else selName = selCountry.name;
  }
  const char* boxLabel = haveSel ? selName.c_str()
                                 : (selCode.empty() ? Tr("vpn_none", lang) : selCode.c_str());
  dl->AddText(ImVec2(textX, midY - lineH * 0.5f),
              ImGui::GetColorU32(haveSel ? t.text : t.dim), boxLabel);
  const ImVec2 ch(boxEnd.x - 20 * scale_, midY - 2 * scale_);
  dl->AddLine(ch, ImVec2(ch.x + 5 * scale_, ch.y + 5 * scale_), ImGui::GetColorU32(t.dim),
              1.6f * scale_);
  dl->AddLine(ImVec2(ch.x + 10 * scale_, ch.y), ImVec2(ch.x + 5 * scale_, ch.y + 5 * scale_),
              ImGui::GetColorU32(t.dim), 1.6f * scale_);

  // Opening the list is one of the moments the list is refreshed.
  if (ImGui::IsItemClicked()) relays::RefreshAsync();
  if (ImGui::IsItemClicked() || st_->vpnList != 0) {
    st_->vpnList = 0;
    ImGui::OpenPopup("##vpnlocpop");
  }
  if (gRtl) {
    ImGui::SameLine(0, 14 * scale_);
    TxtEnd(Tr("vpn_location", lang));
  }
  // The list drops down from the field and stops at the window edge, scrolling
  // instead of running off it.
  const float below = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() -
                      (boxPos.y + boxH) - 16 * scale_;
  const float maxH = below > 120 * scale_ ? (below < 330 * scale_ ? below : 330 * scale_)
                                          : 120 * scale_;
  ImGui::SetNextWindowPos(ImVec2(boxPos.x, boxPos.y + boxH + 6 * scale_));
  ImGui::SetNextWindowSizeConstraints(ImVec2(boxW, 0), ImVec2(boxW, maxH));
  if (ImGui::BeginPopup("##vpnlocpop")) {
    ImDrawList* pl = ImGui::GetWindowDrawList();
    if (rs.countries.empty()) {
      TxtBody(Tr("vpn_nolist", lang));
    }
    // In Arabic the list is ordered by the Arabic name, so it reads as a list
    // an Arabic speaker expects rather than one sorted by the English labels.
    std::vector<int> order(rs.countries.size());
    for (int i = 0; i < (int)order.size(); i++) order[i] = i;
    auto logicalName = [&](const relays::Country& c) {
      std::string a = (lang == 1) ? vpngate::NameArabic(c.code) : std::string();
      return a.empty() ? c.name : a;
    };
    if (lang == 1)
      std::sort(order.begin(), order.end(), [&](int a, int b) {
        return logicalName(rs.countries[a]) < logicalName(rs.countries[b]);
      });
    for (int oi = 0; oi < (int)order.size(); oi++) {
      const relays::Country& c = rs.countries[order[oi]];
      const int i = oi;
      ImGui::PushID(i);
      if (ImGui::Selectable("##c", c.code == selCode, 0, ImVec2(boxW - 26 * scale_, rowH))) {
        relays::Select(c.code);
        ImGui::CloseCurrentPopup();
      }
      const ImVec2 rmin = ImGui::GetItemRectMin();
      const ImVec2 rmax = ImGui::GetItemRectMax();
      const float cy = (rmin.y + rmax.y) * 0.5f;
      DrawFlag(pl, ImVec2(rmin.x + 10 * scale_, cy - flagH * 0.5f), flagW, c.code.c_str());
      const std::string shown = (lang == 1) ? ShapeArabicUtf8(logicalName(c)) : c.name;
      pl->AddText(ImVec2(rmin.x + 10 * scale_ + flagW + 10 * scale_, cy - lineH * 0.5f),
                  ImGui::GetColorU32(t.text), shown.c_str());
      char count[48];
      snprintf(count, sizeof count, "%d %s", c.relays, Tr("vpn_relays", lang));
      const ImVec2 cw = ImGui::CalcTextSize(count);
      pl->AddText(ImVec2(rmax.x - cw.x - 10 * scale_, cy - lineH * 0.5f),
                  ImGui::GetColorU32(t.dim), count);
      ImGui::PopID();
    }
    if (rs.stale) {
      TxtBody(Tr("vpn_stale", lang));
    }
    ImGui::EndPopup();
  }
  // A chosen country that dropped out of the list keeps its place and says so.
  // Nothing switches him to another country on its own.
  if (relays::MissingRelay()) {
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
    TxtWrap(Tr("vpn_no_relay", lang));
    ImGui::PopStyleColor();
  }

  // When the list is not there, or is old, the tab says what happened and gives
  // him the one thing he can do about it. A fetch that fails silently is what
  // made the first report impossible to act on.
  const std::string fetchWhy = relays::LastError();
  const std::string fetchHost = relays::LastHost();
  if (!rs.have || rs.stale) {
    ImGui::Dummy(ImVec2(0, 6));
    if (!fetchWhy.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
      char why[512];
      snprintf(why, sizeof why, "%s %s", Tr("vpn_why", lang), fetchWhy.c_str());
      TxtWrap(why);
      ImGui::PopStyleColor();
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8 * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16 * scale_, 7 * scale_));
    if (ButtonStart(Lbl("vpn_retry", lang, "vpnretry").c_str())) relays::RefreshAsync();
    ImGui::PopStyleVar(2);
  } else if (fetchHost.rfind("http://", 0) == 0) {
    ImGui::Dummy(ImVec2(0, 6));
    TxtBody(Tr("vpn_mirror", lang));
  }

  ImGui::Dummy(ImVec2(0, 10));

  // In a CI preview the demo state stands in for a configured provider, so the
  // screenshot shows the real faces of the tab.
  const bool configured = vpn::Configured() || st_->vpnDemo > 0;
  const bool connecting = state == vpn::State::Connecting;
  const bool connected = state == vpn::State::Connected;
  // While it is connecting the button is Stop, not a dead label: a dial that is
  // never going to answer used to leave him with no way out until Windows gave
  // up on its own.
  const char* btnKey = (connected || connecting) ? "vpn_stop" : "vpn_start";
  // A disabled Start is the honest face of "no provider yet": the button can
  // only connect once there is an account and a tunnel to connect to.
  const bool canPress = configured;
  // A dimmed ImGui button loses its label. A muted fill with readable text
  // says "not yet" without hiding what the button will do.
  ImGui::PushStyleColor(ImGuiCol_Button, !canPress ? Mix(t.card, t.accent, 0.22f)
                                     : connected ? Mix(t.card, t.danger, 0.8f)
                                                 : Mix(t.card, t.accent, 0.85f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, !canPress ? Mix(t.card, t.accent, 0.22f)
                                                : connected ? Mix(t.card, t.danger, 0.95f) : t.accent);
  ImGui::PushStyleColor(ImGuiCol_Text, canPress ? ImVec4(0.07f, 0.08f, 0.10f, 1.0f) : t.dim);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10 * scale_);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(30 * scale_, 11 * scale_));
  if (ButtonStart(Lbl(btnKey, lang, "vpnbtn").c_str()) && canPress) {
    if (connected || connecting) {
      vpn::Stop();
    } else {
      // Start re-reads the list too: the exit it connects through should be one
      // that had a relay a moment ago, not one from half an hour back.
      relays::RefreshAsync();
      vpn::Start(vpn::LocationId());
    }
  }
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(3);

  ImGui::Dummy(ImVec2(0, 10));
  const char* stKey = "vpn_noprovider";
  ImVec4 stCol = Mix(t.card, t.dim, 0.3f);
  if (state == vpn::State::Ready) { stKey = "vpn_ready"; stCol = Mix(t.card, t.accent, 0.3f); }
  else if (state == vpn::State::Connecting) { stKey = "vpn_connecting"; stCol = Mix(t.card, t.accent2, 0.3f); }
  else if (state == vpn::State::Connected) { stKey = "vpn_on"; stCol = Mix(t.card, t.good, 0.35f); }
  else if (state == vpn::State::Error) { stKey = "vpn_error"; stCol = Mix(t.card, t.danger, 0.35f); }
  Pill(Tr(stKey, lang), stCol, t.text);

  // What the connect is actually doing, in words: the stage, the relay it is on
  // and, when the fallback is in use, the transport. This is the line that turns
  // a minute of "Connecting..." into something he can read.
  if (connecting) {
    const vpn::Stage stg = vpn::GetStage();
    const char* sk = "vpn_st_pick";
    if (stg == vpn::Stage::SettingUp) sk = "vpn_st_setup";
    else if (stg == vpn::Stage::Dialing) sk = "vpn_st_dial";
    else if (stg == vpn::Stage::Verifying) sk = "vpn_st_verify";
    std::string line = Tr(sk, lang);
    const std::string relay = vpn::StageRelay();
    if (!relay.empty()) line += "  " + relay;
    if (stg != vpn::Stage::Verifying && vpn::StageTransport() == std::string("sstp"))
      line += "  SSTP";
    ImGui::Dummy(ImVec2(0, 6));
    TxtBody(line.c_str());
  }

  // Connected names the server, not only the country: the relays are other
  // people's machines, so which one carries the traffic is his to see.
  if (connected) {
    std::string host = vpn::RelayHost();
    if (host.empty() && st_->vpnDemo > 0) {
      vpngate::Relay demoRelay;
      if (relays::PickRelay(selCode, demoRelay)) host = demoRelay.ip;
    }
    if (!host.empty()) {
      ImGui::Dummy(ImVec2(0, 6));
      ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
      char via[192];
      snprintf(via, sizeof via, "%s %s", Tr("vpn_via", lang), host.c_str());
      TxtWrap(via);
      ImGui::PopStyleColor();
    }
  }

  ImGui::Dummy(ImVec2(0, 8));
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  TxtWrap(Tr(configured ? "vpn_note_ready" : vpn::ProblemKey(), lang));
  const char* ek = vpn::ErrorKey();
  if (state == vpn::State::Error && ek && ek[0]) {
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.danger);
    TxtWrap(Tr(ek, lang));
    ImGui::PopStyleColor();
    // The reason underneath it, in the tunnel's own words: which relay, which
    // transport, the RAS code and Windows' text for that code. Without this the
    // tab could only say that something went wrong.
    std::string d = vpn::Detail();
    std::string line;
    const size_t sp = d.find("server=");
    if (sp != std::string::npos) {
      const size_t sp2 = d.find(' ', sp);
      line = d.substr(sp, sp2 == std::string::npos ? std::string::npos : sp2 - sp);
    }
    const size_t at = d.rfind("dial=");
    if (at != std::string::npos) {
      if (!line.empty()) line += "  ";
      line += d.substr(at);
    }
    if (line.size() > 400) line = line.substr(0, 400) + "...";
    if (!line.empty()) {
      ImGui::Dummy(ImVec2(0, 4));
      ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.dim, t.text, 0.35f));
      TxtWrap(line.c_str());
      ImGui::PopStyleColor();
    }
  }
  ImGui::PopStyleColor();
  CardEnd();
}

// ---- Voice Fix tab: consented download of TalkU's official installer ------
enum class VfDl { Idle = 0, Confirm = 2, Fetching = 3, Downloading = 4, Verifying = 5, Ready = 6, Failed = 7 };
static std::atomic<VfDl> g_vfState{VfDl::Idle};
static std::atomic<uint64_t> g_vfGot{0}, g_vfTotal{0};
static std::thread g_vfThread;
static std::mutex g_vfMtx;
static std::string g_vfErr, g_vfTag;
static std::wstring g_vfFile;

static void VfFail(const std::string& err) {
  {
    std::lock_guard<std::mutex> lk(g_vfMtx);
    g_vfErr = err;
  }
  g_vfState = VfDl::Failed;
}

static void VfStartDownload() {
  if (g_vfThread.joinable()) g_vfThread.join();
  g_vfGot = 0;
  g_vfTotal = 0;
  g_vfState = VfDl::Fetching;
  g_vfThread = std::thread([] {
    TalkURelease rel;
    std::string err;
    if (!FetchTalkURelease(rel, err)) return VfFail(err);
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      g_vfTag = rel.tag;
    }
    g_vfState = VfDl::Downloading;
    std::wstring out = TalkUDownloadPath();
    if (!DownloadTalkU(rel, out, &g_vfGot, &g_vfTotal, err)) return VfFail(err);
    g_vfState = VfDl::Verifying;
    std::string hex;
    if (!Sha256FileHex(out, hex, err)) {
      DeleteFileW(out.c_str());
      return VfFail(err);
    }
    if (hex != rel.sha256) {
      DeleteFileW(out.c_str());
      return VfFail("the downloaded file does not match the hash GitHub publishes - deleted it, nothing was installed");
    }
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      g_vfFile = out;
    }
    g_vfState = VfDl::Ready;
  });
}

void UiRuntime::drawVoiceFix() {
  Config& cfg = *st_->cfg;
  int lang, theme;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    lang = cfg.lang;
    theme = cfg.theme;
  }
  const Theme& t = GetTheme(theme);
  static bool previewDone = false;
  if (!previewDone && st_->vfPreview) {
    previewDone = true;
    g_vfState = (VfDl)st_->vfPreview;
    if (st_->vfPreview == 4) {
      g_vfTotal = 7737172;
      g_vfGot = 2600000;
    }
    if (st_->vfPreview == 6) {
      g_vfTag = "v3.0";
      g_vfFile = TalkUDownloadPath();
    }
  }
  static TalkUInfo tu;
  static double lastScan = -100.0;
  double now = ImGui::GetTime();
  if (now - lastScan > 5.0) {
    tu = DetectTalkU();
    lastScan = now;
  }

  // The page is a stack of two cards, so a short window scrolls instead of
  // clipping the buttons at the bottom.
  const float cardW = ImGui::GetContentRegionAvail().x;
  const float gap = 12 * scale_;
  CardBeginAuto("##vfhead", cardW, t, scale_);
  CardTitle(Tr("vf_head", lang), nullptr, t, scale_);
  TxtWrap(Tr("vf_desc", lang));
  ImGui::Dummy(ImVec2(0, 6 * scale_));
  TxtBody(Tr("vf_honest", lang));
  CardEnd();
  ImGui::Dummy(ImVec2(0, gap));
  CardBeginAuto("##vfstate", cardW, t, scale_);
  if (tu.installed) {
    Pill(Tr("vf_found", lang), Mix(t.card, t.accent, 0.35f), t.text);
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
    if (!tu.version.empty())
      ImGui::Text("%s: %s", Tr("vf_version", lang), Narrow(tu.version).c_str());
    {
      std::string vfLine = std::string(Tr("vf_path", lang)) + ": " + Narrow(tu.exe);
      TxtWrap(vfLine.c_str());
    }
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 4));
    if (ButtonStart(Lbl("vf_open", lang, "vfopen").c_str()))
      ShellExecuteW(hwnd_, L"open", tu.exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  } else {

  Pill(Tr("vf_missing", lang), Mix(t.card, t.accent2, 0.25f), t.text);
  ImGui::Dummy(ImVec2(0, 6));
  VfDl dl = g_vfState.load();
  if (dl == VfDl::Idle) {
    // The consent wording stays on the page beside the button, so the single
    // press is informed consent (no extra confirmation screen).
    TxtWrap(Tr("vf_consent", lang));
    ImGui::Dummy(ImVec2(0, 6));
    {
      // One measured row: the install button at the reading start, the quiet
      // link to the official page beside it, in either language.
      const std::string vfInst = Lbl("vf_install", lang, "vfinst");
      const std::string vfPage = Lbl("vf_or_page", lang, "vfpage");
      const char* vfLabels[2] = {vfInst.c_str(), vfPage.c_str()};
      const int vfHit = ButtonRow(vfLabels, 2, 10 * scale_, true);
      if (vfHit == 0) VfStartDownload();
      else if (vfHit == 1)
        ShellExecuteW(hwnd_, L"open", L"https://github.com/xmope/TalkU/releases", nullptr, nullptr,
                      SW_SHOWNORMAL);
    }
    ImGui::Dummy(ImVec2(0, 4));
    TxtBody(Tr("vf_get_hint", lang));
  } else if (dl == VfDl::Fetching || dl == VfDl::Downloading || dl == VfDl::Verifying) {
    const char* key = dl == VfDl::Fetching ? "vf_fetching" : dl == VfDl::Downloading ? "vf_downloading" : "vf_verifying";
    Txt(Tr(key, lang));
    uint64_t got = g_vfGot.load(), total = g_vfTotal.load();
    if (dl == VfDl::Downloading && total > 0) {
      char ov[64];
      std::snprintf(ov, sizeof ov, "%.1f / %.1f MB", got / 1048576.0, total / 1048576.0);
      ImGui::ProgressBar((float)((double)got / (double)total), ImVec2(-1, 0), ov);
    }
  } else if (dl == VfDl::Ready) {
    std::string tag;
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      tag = g_vfTag;
    }
    {
      std::string vfLine = std::string(Tr("vf_ready", lang)) + " (" + tag + ")";
      TxtWrap(vfLine.c_str());
    }
    ImGui::Dummy(ImVec2(0, 6));
    auto doRun = [&]() {
      std::wstring f;
      {
        std::lock_guard<std::mutex> lk(g_vfMtx);
        f = g_vfFile;
      }
      if (!f.empty()) ShellExecuteW(hwnd_, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    auto doDiscard = [&]() {
      std::wstring f;
      {
        std::lock_guard<std::mutex> lk(g_vfMtx);
        f = g_vfFile;
        g_vfFile.clear();
      }
      if (!f.empty()) DeleteFileW(f.c_str());
      g_vfState = VfDl::Idle;
    };
    {
      const std::string vfRun = Lbl("vf_run", lang, "vfrun");
      const std::string vfDel = Lbl("vf_cancel", lang, "vfdel");
      const char* vfLabels[2] = {vfRun.c_str(), vfDel.c_str()};
      const int vfHit = ButtonRow(vfLabels, 2, 10 * scale_, true);
      if (vfHit == 0) doRun();
      else if (vfHit == 1) doDiscard();
    }
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, t.accent2);
    TxtWrap(Tr("vf_failed", lang));
    ImGui::PopStyleColor();
    std::string e;
    {
      std::lock_guard<std::mutex> lk(g_vfMtx);
      e = g_vfErr;
    }
    if (!e.empty()) {
      TxtBody(e.c_str());
    }
    ImGui::Dummy(ImVec2(0, 4));
    {
      const std::string vfRetry = Lbl("vf_retry", lang, "vfretry");
      const std::string vfCancel = Lbl("vf_cancel", lang, "vfcancel2");
      const char* vfLabels[2] = {vfRetry.c_str(), vfCancel.c_str()};
      const int vfHit = ButtonRow(vfLabels, 2, 10 * scale_);
      if (vfHit == 0) VfStartDownload();
      else if (vfHit == 1) g_vfState = VfDl::Idle;
    }
    }
  }
  CardEnd();
}
