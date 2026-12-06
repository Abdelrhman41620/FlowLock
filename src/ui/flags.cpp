#include "ui/flags.h"

#include <cstring>

namespace {

// Every flag is a handful of bands plus, for a few, a dot or a cross. That is
// enough to read at 20 pixels without shipping image assets.
struct Flag {
  const char* code;
  unsigned char kind;  // 0 = bands, 1 = US canton, 2 = UK cross, 3 = Nordic cross, 4 = dot
  unsigned char dir;   // 0 = horizontal bands, 1 = vertical bands
  ImU32 a, b, c;       // bands, top-to-bottom or left-to-right
  ImU32 mark;          // dot / cross / canton colour
};

ImU32 Rgb(int r, int g, int b) { return IM_COL32(r, g, b, 255); }

const Flag kFlags[] = {
    {"IN", 0, 0, Rgb(255, 153, 51), Rgb(255, 255, 255), Rgb(19, 136, 8), Rgb(0, 0, 128)},
    {"NL", 0, 0, Rgb(174, 28, 40), Rgb(255, 255, 255), Rgb(33, 70, 139), 0},
    {"DE", 0, 0, Rgb(0, 0, 0), Rgb(221, 0, 0), Rgb(255, 206, 0), 0},
    {"FR", 0, 1, Rgb(0, 85, 164), Rgb(255, 255, 255), Rgb(239, 65, 53), 0},
    {"IT", 0, 1, Rgb(0, 146, 70), Rgb(255, 255, 255), Rgb(206, 43, 55), 0},
    {"BE", 0, 1, Rgb(0, 0, 0), Rgb(253, 218, 36), Rgb(239, 51, 64), 0},
    {"IE", 0, 1, Rgb(22, 155, 98), Rgb(255, 255, 255), Rgb(255, 136, 62), 0},
    {"RO", 0, 1, Rgb(0, 43, 127), Rgb(252, 209, 22), Rgb(206, 17, 38), 0},
    {"PL", 0, 0, Rgb(255, 255, 255), Rgb(220, 20, 60), Rgb(220, 20, 60), 0},
    {"AT", 0, 0, Rgb(237, 41, 57), Rgb(255, 255, 255), Rgb(237, 41, 57), 0},
    {"HU", 0, 0, Rgb(205, 42, 62), Rgb(255, 255, 255), Rgb(67, 111, 77), 0},
    {"BG", 0, 0, Rgb(255, 255, 255), Rgb(0, 150, 110), Rgb(214, 38, 18), 0},
    {"CZ", 0, 0, Rgb(255, 255, 255), Rgb(215, 20, 26), Rgb(215, 20, 26), Rgb(17, 69, 126)},
    {"CH", 3, 0, Rgb(218, 41, 28), Rgb(218, 41, 28), Rgb(218, 41, 28), Rgb(255, 255, 255)},
    {"DK", 3, 0, Rgb(198, 12, 48), Rgb(198, 12, 48), Rgb(198, 12, 48), Rgb(255, 255, 255)},
    {"NO", 3, 0, Rgb(186, 12, 47), Rgb(186, 12, 47), Rgb(186, 12, 47), Rgb(255, 255, 255)},
    {"SE", 3, 0, Rgb(0, 106, 167), Rgb(0, 106, 167), Rgb(0, 106, 167), Rgb(254, 204, 2)},
    {"FI", 3, 0, Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(0, 47, 108)},
    {"IS", 3, 0, Rgb(2, 82, 156), Rgb(2, 82, 156), Rgb(2, 82, 156), Rgb(215, 40, 40)},
    {"GB", 2, 0, Rgb(1, 33, 105), Rgb(1, 33, 105), Rgb(1, 33, 105), Rgb(255, 255, 255)},
    {"US", 1, 0, Rgb(178, 34, 52), Rgb(255, 255, 255), Rgb(178, 34, 52), Rgb(60, 59, 110)},
    {"CA", 0, 1, Rgb(255, 0, 0), Rgb(255, 255, 255), Rgb(255, 0, 0), Rgb(255, 0, 0)},
    {"JP", 4, 0, Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(188, 0, 45)},
    {"TR", 4, 0, Rgb(227, 10, 23), Rgb(227, 10, 23), Rgb(227, 10, 23), Rgb(255, 255, 255)},
    {"HK", 4, 0, Rgb(222, 41, 16), Rgb(222, 41, 16), Rgb(222, 41, 16), Rgb(255, 255, 255)},
    {"SG", 0, 0, Rgb(237, 41, 57), Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(255, 255, 255)},
    {"AE", 0, 1, Rgb(0, 115, 47), Rgb(255, 255, 255), Rgb(0, 0, 0), Rgb(255, 0, 0)},
    {"SA", 0, 0, Rgb(0, 122, 61), Rgb(0, 122, 61), Rgb(0, 122, 61), Rgb(255, 255, 255)},
    {"EG", 0, 0, Rgb(206, 17, 38), Rgb(255, 255, 255), Rgb(0, 0, 0), Rgb(192, 147, 0)},
    {"ZA", 0, 0, Rgb(0, 122, 77), Rgb(255, 179, 0), Rgb(0, 0, 0), Rgb(0, 0, 0)},
    {"BR", 4, 0, Rgb(0, 155, 58), Rgb(0, 155, 58), Rgb(0, 155, 58), Rgb(254, 223, 0)},
    {"AU", 2, 0, Rgb(0, 0, 139), Rgb(0, 0, 139), Rgb(0, 0, 139), Rgb(255, 255, 255)},
    {"NZ", 2, 0, Rgb(0, 36, 125), Rgb(0, 36, 125), Rgb(0, 36, 125), Rgb(204, 20, 20)},
    {"ES", 0, 0, Rgb(198, 11, 30), Rgb(255, 196, 0), Rgb(198, 11, 30), 0},
    {"PT", 0, 1, Rgb(0, 102, 0), Rgb(255, 0, 0), Rgb(255, 0, 0), Rgb(255, 204, 0)},
    {"GR", 0, 0, Rgb(13, 94, 175), Rgb(255, 255, 255), Rgb(13, 94, 175), Rgb(13, 94, 175)},
    {"UA", 0, 0, Rgb(0, 87, 183), Rgb(255, 215, 0), Rgb(255, 215, 0), 0},
    {"RU", 0, 0, Rgb(255, 255, 255), Rgb(0, 57, 166), Rgb(213, 43, 30), 0},
    {"IL", 0, 0, Rgb(255, 255, 255), Rgb(0, 56, 184), Rgb(255, 255, 255), Rgb(0, 56, 184)},
    {"PK", 0, 0, Rgb(1, 65, 28), Rgb(1, 65, 28), Rgb(1, 65, 28), Rgb(255, 255, 255)},
    {"BD", 4, 0, Rgb(0, 106, 78), Rgb(0, 106, 78), Rgb(0, 106, 78), Rgb(244, 42, 65)},
    {"ID", 0, 0, Rgb(206, 17, 38), Rgb(255, 255, 255), Rgb(255, 255, 255), 0},
    {"MY", 0, 0, Rgb(204, 0, 1), Rgb(255, 255, 255), Rgb(1, 0, 102), Rgb(255, 204, 0)},
    {"TH", 0, 0, Rgb(163, 25, 49), Rgb(255, 255, 255), Rgb(36, 55, 118), 0},
    {"VN", 4, 0, Rgb(218, 37, 29), Rgb(218, 37, 29), Rgb(218, 37, 29), Rgb(255, 255, 0)},
    {"KR", 4, 0, Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(205, 46, 58)},
    {"MX", 0, 1, Rgb(0, 104, 71), Rgb(255, 255, 255), Rgb(206, 17, 38), Rgb(140, 100, 60)},
    {"AR", 0, 0, Rgb(116, 172, 223), Rgb(255, 255, 255), Rgb(116, 172, 223), Rgb(247, 179, 43)},
    {"CL", 1, 0, Rgb(255, 255, 255), Rgb(255, 255, 255), Rgb(213, 43, 30), Rgb(0, 57, 166)},
    {"NG", 0, 1, Rgb(0, 135, 81), Rgb(255, 255, 255), Rgb(0, 135, 81), 0},
    {"KE", 0, 0, Rgb(0, 0, 0), Rgb(187, 0, 0), Rgb(0, 102, 0), Rgb(255, 255, 255)},
    {"MA", 4, 0, Rgb(193, 39, 45), Rgb(193, 39, 45), Rgb(193, 39, 45), Rgb(0, 98, 51)},
    {"DZ", 0, 1, Rgb(0, 98, 51), Rgb(255, 255, 255), Rgb(210, 16, 52), Rgb(210, 16, 52)},
    {"TN", 4, 0, Rgb(227, 0, 15), Rgb(227, 0, 15), Rgb(227, 0, 15), Rgb(255, 255, 255)},
    {"QA", 0, 1, Rgb(255, 255, 255), Rgb(141, 27, 61), Rgb(141, 27, 61), 0},
    {"KW", 0, 0, Rgb(0, 122, 61), Rgb(255, 255, 255), Rgb(206, 17, 38), Rgb(0, 0, 0)},
    {"JO", 1, 0, Rgb(0, 0, 0), Rgb(255, 255, 255), Rgb(0, 122, 61), Rgb(206, 17, 38)},
    {"LK", 0, 1, Rgb(141, 32, 44), Rgb(255, 190, 41), Rgb(0, 100, 66), Rgb(255, 127, 0)},
};

const Flag* Find(const char* code) {
  if (!code || !code[0] || !code[1]) return nullptr;
  for (const auto& f : kFlags) {
    if (f.code[0] == code[0] && f.code[1] == code[1]) return &f;
  }
  return nullptr;
}

}  // namespace

bool KnownFlag(const char* code) { return Find(code) != nullptr; }

void DrawFlag(ImDrawList* dl, ImVec2 p, float w, const char* code) {
  const float h = w * 2.0f / 3.0f;
  const ImVec2 q(p.x + w, p.y + h);
  const float r = 2.0f;
  const Flag* f = Find(code);
  if (!f) {
    // Unknown country: a neutral badge with its code, never a guess.
    dl->AddRectFilled(p, q, IM_COL32(70, 74, 84, 255), r);
    dl->AddRect(p, q, IM_COL32(110, 116, 128, 255), r);
    char t[3] = {code && code[0] ? code[0] : '?', code && code[1] ? code[1] : '?', 0};
    ImVec2 ts = ImGui::CalcTextSize(t);
    dl->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), IM_COL32(200, 205, 214, 255), t);
    return;
  }
  dl->AddRectFilled(p, q, f->a, r);
  if (f->kind == 0) {
    if (f->dir == 0) {
      dl->AddRectFilled(ImVec2(p.x, p.y + h / 3), ImVec2(q.x, p.y + 2 * h / 3), f->b);
      dl->AddRectFilled(ImVec2(p.x, p.y + 2 * h / 3), q, f->c);
    } else {
      dl->AddRectFilled(ImVec2(p.x + w / 3, p.y), ImVec2(p.x + 2 * w / 3, q.y), f->b);
      dl->AddRectFilled(ImVec2(p.x + 2 * w / 3, p.y), q, f->c);
    }
    if (f->mark) dl->AddCircleFilled(ImVec2(p.x + w * 0.5f, p.y + h * 0.5f), h * 0.14f, f->mark);
  } else if (f->kind == 1) {  // stripes + canton
    for (int i = 1; i < 7; i += 2)
      dl->AddRectFilled(ImVec2(p.x, p.y + h * i / 7.0f), ImVec2(q.x, p.y + h * (i + 1) / 7.0f), f->b);
    dl->AddRectFilled(p, ImVec2(p.x + w * 0.45f, p.y + h * 0.54f), f->mark);
  } else if (f->kind == 2) {  // diagonal-ish saltire, close enough at this size
    float t = h * 0.18f;
    dl->AddLine(ImVec2(p.x, p.y + h * 0.5f), ImVec2(q.x, p.y + h * 0.5f), f->mark, t);
    dl->AddLine(ImVec2(p.x + w * 0.5f, p.y), ImVec2(p.x + w * 0.5f, q.y), f->mark, t);
    dl->AddLine(ImVec2(p.x, p.y), q, f->mark, t * 0.6f);
    dl->AddLine(ImVec2(p.x, q.y), ImVec2(q.x, p.y), f->mark, t * 0.6f);
    dl->AddLine(ImVec2(p.x, p.y + h * 0.5f), ImVec2(q.x, p.y + h * 0.5f), f->c, t * 0.4f);
    dl->AddLine(ImVec2(p.x + w * 0.5f, p.y), ImVec2(p.x + w * 0.5f, q.y), f->c, t * 0.4f);
  } else if (f->kind == 3) {  // Nordic cross
    float t = h * 0.22f;
    dl->AddLine(ImVec2(p.x, p.y + h * 0.5f), ImVec2(q.x, p.y + h * 0.5f), f->mark, t);
    dl->AddLine(ImVec2(p.x + w * 0.35f, p.y), ImVec2(p.x + w * 0.35f, q.y), f->mark, t);
  } else {  // dot
    dl->AddCircleFilled(ImVec2(p.x + w * 0.5f, p.y + h * 0.5f), h * 0.24f, f->mark);
  }
  dl->AddRect(p, q, IM_COL32(0, 0, 0, 90), r);
}
