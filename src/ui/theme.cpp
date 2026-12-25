#include "ui/theme.h"

#include <algorithm>
#include <cmath>

static ImVec4 H(unsigned rgb, float a = 1.0f) {
  return ImVec4(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a);
}

// The design's own palettes, first and default. Glass Dark and Glass Light are
// the pair the app is built around: a soft gradient stage, translucent panes
// over it, one teal accent and a periwinkle second. The rest are kept for
// people who had picked them before; they now draw in the same shapes.
static const Theme kThemes[kThemeCount] = {
    // 0 - Glass Dark (default)
    {"Glass Dark", H(0x080C14), H(0x111822, 0.72f), H(0x1B2432, 0.72f), H(0xEEF4F3), H(0x9BAEB4),
     H(0x7FE3C0), H(0xA9C6FF), H(0xFFFFFF, 0.10f), H(0xFF8C8C), H(0x7FE3C0)},
    // 1 - Glass Light
    {"Glass Light", H(0xF4F2EC), H(0xFFFFFF, 0.62f), H(0xFFFFFF, 0.78f), H(0x16211F), H(0x5C6B69),
     H(0x0F7A65), H(0x2E5FBF), H(0x17211F, 0.09f), H(0xB23B3B), H(0x0F7A65)},
    // 2 - Eye Comfort
    {"Eye Comfort", H(0x1E1F22), H(0x282A2E), H(0x31343A), H(0xD8D9D3), H(0x8F9391), H(0x8DB9A8),
     H(0x7FA6C4), H(0x3A3D43), H(0xD98C8C), H(0x8DC7A0)},
    // 3 - Pitch Black
    {"Pitch Black", H(0x0A0A0B), H(0x151517), H(0x1F1F22), H(0xD0D0CE), H(0x80807F), H(0x93ABCB),
     H(0x7E94B8), H(0x2A2A2D), H(0xD98C8C), H(0x8DC7A0)},
    // 4 - Slate Gray
    {"Slate Gray", H(0x2A2D33), H(0x343840), H(0x3E434C), H(0xDADBD7), H(0x9297A0), H(0x93B2CA),
     H(0x8AA1C4), H(0x464B55), H(0xD98C8C), H(0x8DC7A0)},
    // 5 - Nebula Rainbow
    {"Nebula Rainbow", H(0x1E1B2B), H(0x2A2639), H(0x352F48), H(0xDEDAEA), H(0x9690AB), H(0xA992D6),
     H(0xE59CC4), H(0x413A57), H(0xE08A9A), H(0x93D1B0)},
    // 6 - Aqua Mint
    {"Aqua Mint", H(0x17262A), H(0x1F3338), H(0x294045), H(0xD6E5E0), H(0x8AA39F), H(0x6FCDB4),
     H(0x6BA9D6), H(0x2F4A50), H(0xDC8F8F), H(0x8ED6A8)},
    // 7 - Midnight Cyber
    {"Midnight Cyber", H(0x0F1624), H(0x172236), H(0x1F2D46), H(0xD3DDE9), H(0x8494AB), H(0x5EC6D6),
     H(0x6F8FE0), H(0x26364F), H(0xDC8F9A), H(0x8DD0AE)},
};

const Theme& GetTheme(int idx) {
  if (idx < 0 || idx >= kThemeCount) idx = 0;
  return kThemes[idx];
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) {
  return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

bool IsLight(const Theme& t) { return (0.2126f * t.bg.x + 0.7152f * t.bg.y + 0.0722f * t.bg.z) > 0.5f; }

Tok Tokens(const Theme& t) {
  Tok k;
  const bool light = IsLight(t);
  const ImVec4 ink = light ? ImVec4(0.09f, 0.13f, 0.12f, 1.f) : ImVec4(1.f, 1.f, 1.f, 1.f);
  k.line = t.border;
  k.line2 = ImVec4(ink.x, ink.y, ink.z, light ? 0.15f : 0.16f);
  k.rim = ImVec4(1.f, 1.f, 1.f, light ? 0.75f : 0.16f);
  k.chip = ImVec4(ink.x, ink.y, ink.z, light ? 0.05f : 0.07f);
  k.hot = ImVec4(ink.x, ink.y, ink.z, light ? 0.045f : 0.05f);
  k.accBg = ImVec4(t.accent.x, t.accent.y, t.accent.z, light ? 0.10f : 0.14f);
  k.acc2Bg = ImVec4(t.accent2.x, t.accent2.y, t.accent2.z, light ? 0.10f : 0.14f);
  k.goodBg = ImVec4(t.good.x, t.good.y, t.good.z, light ? 0.10f : 0.14f);
  k.dangerBg = ImVec4(t.danger.x, t.danger.y, t.danger.z, light ? 0.10f : 0.16f);
  k.track = ImVec4(ink.x, ink.y, ink.z, light ? 0.16f : 0.18f);
  k.knob = ImVec4(1.f, 1.f, 1.f, 1.f);
  k.onText = light ? ImVec4(0.05f, 0.12f, 0.10f, 1.f) : ImVec4(1.f, 1.f, 1.f, 1.f);
  return k;
}

void ApplyTheme(int idx, float scale) {
  const Theme& t = GetTheme(idx);
  const bool light = IsLight(t);
  const Tok k = Tokens(t);
  ImGuiStyle s = ImGuiStyle();
  // The design's geometry: 24 at the window, 18 on a pane, 12 on a field, and
  // pills for anything that is a chip or a switch.
  s.WindowRounding = 0;
  s.ChildRounding = 18;
  s.FrameRounding = 12;
  s.PopupRounding = 14;
  s.GrabRounding = 999;
  s.TabRounding = 12;
  s.ScrollbarRounding = 999;
  s.WindowPadding = ImVec2(20, 18);
  s.FramePadding = ImVec2(14, 9);
  s.ItemSpacing = ImVec2(12, 10);
  s.CellPadding = ImVec2(10, 9);
  s.ScrollbarSize = 10;
  s.WindowBorderSize = 0;
  s.ChildBorderSize = 1;
  s.FrameBorderSize = 1;
  s.ScaleAllSizes(scale);
  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = t.text;
  c[ImGuiCol_TextDisabled] = t.dim;
  c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ChildBg] = t.card;
  c[ImGuiCol_PopupBg] = Mix(t.card, t.bg, 0.15f);
  c[ImGuiCol_Border] = k.line;
  c[ImGuiCol_FrameBg] = k.chip;
  c[ImGuiCol_FrameBgHovered] = Mix(k.chip, t.accent, 0.10f);
  c[ImGuiCol_FrameBgActive] = Mix(k.chip, t.accent, 0.18f);
  c[ImGuiCol_Button] = k.chip;
  c[ImGuiCol_ButtonHovered] = Mix(k.chip, t.accent, 0.16f);
  c[ImGuiCol_ButtonActive] = Mix(k.chip, t.accent, 0.28f);
  c[ImGuiCol_Header] = k.accBg;
  c[ImGuiCol_HeaderHovered] = Mix(k.accBg, t.accent, 0.10f);
  c[ImGuiCol_HeaderActive] = Mix(k.accBg, t.accent, 0.20f);
  c[ImGuiCol_SliderGrab] = t.accent;
  c[ImGuiCol_SliderGrabActive] = Mix(t.accent, t.text, 0.25f);
  c[ImGuiCol_CheckMark] = t.accent;
  c[ImGuiCol_Separator] = k.line;
  c[ImGuiCol_TableHeaderBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_TableBorderLight] = k.line;
  c[ImGuiCol_TableBorderStrong] = k.line;
  c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_TableRowBgAlt] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ScrollbarGrab] = k.line2;
  c[ImGuiCol_ScrollbarGrabHovered] = Mix(k.line2, t.accent, 0.25f);
  c[ImGuiCol_ScrollbarGrabActive] = t.accent;
  c[ImGuiCol_TextSelectedBg] = Mix(k.chip, t.accent, 0.35f);
  c[ImGuiCol_NavHighlight] = k.accBg;
  (void)light;
  ImGui::GetStyle() = s;
}
