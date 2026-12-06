#pragma once
#include "imgui.h"

// Small country flags drawn with vector primitives.
//
// Windows does not render regional-indicator emoji as flags (it shows the two
// letters), and ImGui's font has no flag glyphs at all, so the flags here are
// drawn: stripes, crosses and dots. An unknown country gets a neutral badge
// with its code, never a wrong flag.
void DrawFlag(ImDrawList* dl, ImVec2 p, float w, const char* code);
bool KnownFlag(const char* code);
