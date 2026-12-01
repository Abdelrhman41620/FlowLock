#pragma once
#include <string>
// Shapes Arabic text (joining forms + lam-alef) and reorders it to visual order
// so Dear ImGui, which has no text shaping, can draw it left-to-right.
std::string ShapeArabicUtf8(const std::string& logical);
