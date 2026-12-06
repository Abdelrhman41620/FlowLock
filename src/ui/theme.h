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
