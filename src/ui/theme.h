#pragma once
#include "imgui.h"

struct Theme {
  const char* name;
  ImVec4 bg, card, cardHi, text, dim, accent, accent2, border, danger, good;
};
constexpr int kThemeCount = 8;
const Theme& GetTheme(int idx);
void ApplyTheme(int idx, float scale);
ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t);

// True for the palettes that sit on a light stage. Everything that draws a
// white hairline, a white wash or a glow asks this instead of testing colours
// at each call site.
bool IsLight(const Theme& t);

// The tints the design needs beyond the ten core colours: two hairline weights,
// the lit rim on top of a pane, chip and hover fills, the four tinted fills a
// state pill uses, and the switch track and knob.
struct Tok {
  ImVec4 line, line2, rim, chip, hot;
  ImVec4 accBg, acc2Bg, goodBg, dangerBg;
  ImVec4 track, knob, onText;
};
Tok Tokens(const Theme& t);
