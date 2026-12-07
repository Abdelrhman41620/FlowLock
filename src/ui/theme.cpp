#include "ui/theme.h"

static ImVec4 H(unsigned rgb, float a = 1.0f) {
  return ImVec4(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a);
}

// Eye-friendly rules used in every theme: no pure white text on dark, no #000/#FFF
// large surfaces except the explicit OLED theme (kept at #0A0A0B), desaturated accents,
// body text contrast kept around 9:1 to 12:1 instead of the harsh 21:1.
static const Theme kThemes[kThemeCount] = {
    {"Eye Comfort", H(0x1E1F22), H(0x282A2E), H(0x31343A), H(0xD8D9D3), H(0x8F9391), H(0x8DB9A8), H(0x7FA6C4),
     H(0x3A3D43), H(0xD98C8C), H(0x8DC7A0)},
    {"Pure Light", H(0xF1EFE9), H(0xFAF9F6), H(0xE8E5DD), H(0x2C2E33), H(0x757A80), H(0x5B84B1), H(0x7C9FC8),
     H(0xD9D5CB), H(0xC86060), H(0x4F9A6B)},
    {"Pitch Black", H(0x0A0A0B), H(0x151517), H(0x1F1F22), H(0xD0D0CE), H(0x80807F), H(0x93ABCB), H(0x7E94B8),
     H(0x2A2A2D), H(0xD98C8C), H(0x8DC7A0)},
    {"Slate Gray", H(0x2A2D33), H(0x343840), H(0x3E434C), H(0xDADBD7), H(0x9297A0), H(0x93B2CA), H(0x8AA1C4),
     H(0x464B55), H(0xD98C8C), H(0x8DC7A0)},
    {"Nebula Rainbow", H(0x1E1B2B), H(0x2A2639), H(0x352F48), H(0xDEDAEA), H(0x9690AB), H(0xA992D6), H(0xE59CC4),
     H(0x413A57), H(0xE08A9A), H(0x93D1B0)},
    {"Aqua Mint", H(0x17262A), H(0x1F3338), H(0x294045), H(0xD6E5E0), H(0x8AA39F), H(0x6FCDB4), H(0x6BA9D6),
     H(0x2F4A50), H(0xDC8F8F), H(0x8ED6A8)},
    {"Midnight Cyber", H(0x0F1624), H(0x172236), H(0x1F2D46), H(0xD3DDE9), H(0x8494AB), H(0x5EC6D6), H(0x6F8FE0),
     H(0x26364F), H(0xDC8F9A), H(0x8DD0AE)},
    // Stealth Glass: layered charcoal, sage for what is working and sand for
    // what needs a look. Chosen as the default look - the shell draws its
    // panes with a light top edge so this palette reads as glass, not as a
    // flat dark rectangle.
    {"Stealth Glass", H(0x0E1013), H(0x171B1F), H(0x1F242A), H(0xDCDAD4), H(0x8A8F98), H(0xA9BFA0), H(0xD9C7A7),
     H(0x252A30), H(0xC98B8B), H(0x9DBE9C)},
};

const Theme& GetTheme(int idx) {
  if (idx < 0 || idx >= kThemeCount) idx = 0;
  return kThemes[idx];
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) {
  return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

void ApplyTheme(int idx, float scale) {
  const Theme& t = GetTheme(idx);
  ImGuiStyle s = ImGuiStyle();
  s.WindowRounding = 16;
  s.ChildRounding = 14;
  s.FrameRounding = 10;
  s.PopupRounding = 14;
  s.GrabRounding = 10;
  s.TabRounding = 10;
  s.ScrollbarRounding = 10;
  s.WindowPadding = ImVec2(18, 16);
  s.FramePadding = ImVec2(12, 9);
  s.ItemSpacing = ImVec2(12, 10);
  // ImGui's default 4px put the tick box and the radio ring right against
  // their labels; 8px matches the rest of the scale.
  s.ItemInnerSpacing = ImVec2(8, 4);
  s.CellPadding = ImVec2(10, 9);
  s.ScrollbarSize = 12;
  // 1px borders: flat surfaces without strokes read as one floating panel.
  // Inputs, combos and checkboxes carry no frame of their own: the tonal step
  // from card to cardHi is the whole affordance, and a hard 1px cage around
  // every field is what made the page read as a form instead of a dashboard.
  s.WindowBorderSize = 0;
  s.ChildBorderSize = 1;
  s.FrameBorderSize = 0;
  s.ScaleAllSizes(scale);
  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = t.text;
  c[ImGuiCol_TextDisabled] = t.dim;
  c[ImGuiCol_WindowBg] = t.bg;
  c[ImGuiCol_ChildBg] = t.card;
  c[ImGuiCol_PopupBg] = t.card;
  c[ImGuiCol_Border] = t.border;
  c[ImGuiCol_FrameBg] = t.cardHi;
  c[ImGuiCol_FrameBgHovered] = Mix(t.cardHi, t.accent, 0.12f);
  c[ImGuiCol_FrameBgActive] = Mix(t.cardHi, t.accent, 0.22f);
  c[ImGuiCol_Button] = t.cardHi;
  c[ImGuiCol_ButtonHovered] = Mix(t.cardHi, t.accent, 0.25f);
  c[ImGuiCol_ButtonActive] = Mix(t.cardHi, t.accent, 0.4f);
  c[ImGuiCol_Header] = Mix(t.card, t.accent, 0.15f);
  c[ImGuiCol_HeaderHovered] = Mix(t.card, t.accent, 0.25f);
  c[ImGuiCol_HeaderActive] = Mix(t.card, t.accent, 0.35f);
  c[ImGuiCol_SliderGrab] = t.accent;
  c[ImGuiCol_SliderGrabActive] = t.accent2;
  c[ImGuiCol_CheckMark] = t.accent;
  c[ImGuiCol_Separator] = t.border;
  c[ImGuiCol_TableHeaderBg] = t.card;
  c[ImGuiCol_TableBorderLight] = t.border;
  c[ImGuiCol_TableBorderStrong] = t.border;
  c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.02f);
  c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ScrollbarGrab] = t.cardHi;
  c[ImGuiCol_ScrollbarGrabHovered] = Mix(t.cardHi, t.accent, 0.3f);
  c[ImGuiCol_ScrollbarGrabActive] = t.accent;
  c[ImGuiCol_TextSelectedBg] = Mix(t.cardHi, t.accent, 0.5f);
  ImGui::GetStyle() = s;
}
