#include "ui/arabic.h"
#include <cstdint>
#include <vector>

namespace {
struct Forms { char32_t base, iso, fin, ini, med; };
const Forms kForms[] = {
    {0x0621, 0xFE80, 0, 0, 0},          {0x0622, 0xFE81, 0xFE82, 0, 0},
    {0x0623, 0xFE83, 0xFE84, 0, 0},     {0x0624, 0xFE85, 0xFE86, 0, 0},
    {0x0625, 0xFE87, 0xFE88, 0, 0},     {0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C},
    {0x0627, 0xFE8D, 0xFE8E, 0, 0},     {0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92},
    {0x0629, 0xFE93, 0xFE94, 0, 0},     {0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98},
    {0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}, {0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0},
    {0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}, {0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8},
    {0x062F, 0xFEA9, 0xFEAA, 0, 0},     {0x0630, 0xFEAB, 0xFEAC, 0, 0},
    {0x0631, 0xFEAD, 0xFEAE, 0, 0},     {0x0632, 0xFEAF, 0xFEB0, 0, 0},
    {0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, {0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8},
    {0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC}, {0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0},
    {0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}, {0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8},
    {0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC}, {0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0},
    {0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4}, {0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8},
    {0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC}, {0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0},
    {0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}, {0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8},
    {0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}, {0x0648, 0xFEED, 0xFEEE, 0, 0},
    {0x0649, 0xFEEF, 0xFEF0, 0, 0},     {0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4},
};
const Forms* Find(char32_t c) {
  for (const auto& f : kForms)
    if (f.base == c) return &f;
  return nullptr;
}
bool IsDiacritic(char32_t c) { return c >= 0x064B && c <= 0x065F; }
bool CanJoinNext(const Forms* f) { return f && f->ini != 0; }
bool IsArabicRange(char32_t c) { return (c >= 0x0600 && c <= 0x06FF) || (c >= 0xFB50 && c <= 0xFEFF); }
// A bracket that is reversed into an RTL run has to open the other way, or
// "(trial)" comes out as ")trial(".
char32_t MirrorBracket(char32_t c) {
  switch (c) {
    case '(': return ')';
    case ')': return '(';
    case '[': return ']';
    case ']': return '[';
    default: return c;
  }
}

std::vector<char32_t> Decode(const std::string& s) {
  std::vector<char32_t> out;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = (unsigned char)s[i];
    char32_t cp;
    int n;
    if (c < 0x80) { cp = c; n = 1; }
    else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
    else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
    else { cp = c & 0x07; n = 4; }
    for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
    out.push_back(cp);
    i += n;
  }
  return out;
}
void Append(std::string& o, char32_t cp) {
  if (cp < 0x80) o += (char)cp;
  else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
  else if (cp < 0x10000) {
    o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F));
  } else {
    o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F));
    o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F));
  }
}
}  // namespace

std::string ShapeArabicUtf8(const std::string& logical) {
  std::vector<char32_t> in = Decode(logical);
  bool any = false;
  for (auto c : in) if (IsArabicRange(c)) { any = true; break; }
  if (!any) return logical;

  // 1. shaping (logical order)
  std::vector<char32_t> sh;
  const size_t n = in.size();
  auto prevJoins = [&](size_t i) -> bool {  // previous base letter joins to this one
    size_t j = i;
    while (j > 0) {
      j--;
      if (IsDiacritic(in[j])) continue;
      return CanJoinNext(Find(in[j]));
    }
    return false;
  };
  auto nextIsArabicLetter = [&](size_t i) -> bool {
    size_t j = i + 1;
    while (j < n && IsDiacritic(in[j])) j++;
    return j < n && Find(in[j]) != nullptr;
  };
  for (size_t i = 0; i < n; i++) {
    char32_t c = in[i];
    const Forms* f = Find(c);
    if (!f) { sh.push_back(c); continue; }
    bool join_prev = prevJoins(i);
    // lam + alef ligature
    if (c == 0x0644 && i + 1 < n) {
      char32_t nx = in[i + 1];
      char32_t iso = 0, fin = 0;
      if (nx == 0x0627) { iso = 0xFEFB; fin = 0xFEFC; }
      else if (nx == 0x0623) { iso = 0xFEF7; fin = 0xFEF8; }
      else if (nx == 0x0625) { iso = 0xFEF9; fin = 0xFEFA; }
      else if (nx == 0x0622) { iso = 0xFEF5; fin = 0xFEF6; }
      if (iso) { sh.push_back(join_prev ? fin : iso); i++; continue; }
    }
    bool join_next = CanJoinNext(f) && nextIsArabicLetter(i);
    char32_t g;
    if (join_prev && join_next && f->med) g = f->med;
    else if (join_prev && f->fin) g = f->fin;
    else if (join_next && f->ini) g = f->ini;
    else g = f->iso;
    sh.push_back(g);
  }

  // 2. bidi: base direction RTL. Runs of Latin/digits stay LTR, everything else is reversed.
  auto isLtr = [](char32_t c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '%';
  };
  auto isNeutral = [](char32_t c) { return c == ' ' || c == '+' || c == '-' || c == ':' || c == '/' || c == '(' || c == ')'; };
  std::vector<bool> dir(sh.size());  // true = LTR
  for (size_t i = 0; i < sh.size(); i++) dir[i] = isLtr(sh[i]);
  // A sign belongs to the number it opens. Left neutral, the '+' of "+15 ms"
  // joined the RTL run and the label printed as "15 ms+".
  for (size_t i = 0; i + 1 < sh.size(); i++)
    if ((sh[i] == '+' || sh[i] == '-') && sh[i + 1] >= '0' && sh[i + 1] <= '9') dir[i] = true;
  for (size_t i = 0; i < sh.size(); i++) {
    if (!isNeutral(sh[i])) continue;
    size_t j = i;
    while (j > 0 && isNeutral(sh[j - 1])) j--;
    size_t k = i;
    while (k + 1 < sh.size() && isNeutral(sh[k + 1])) k++;
    bool before = j > 0 && isLtr(sh[j - 1]);
    bool after = k + 1 < sh.size() && isLtr(sh[k + 1]);
    dir[i] = before && after;
  }
  struct Run { bool ltr; std::vector<char32_t> ch; };
  std::vector<Run> runs;
  for (size_t i = 0; i < sh.size(); i++) {
    if (!runs.empty() && runs.back().ltr == dir[i]) runs.back().ch.push_back(sh[i]);
    else runs.push_back({(bool)dir[i], {sh[i]}});
  }
  std::string out;
  for (size_t r = runs.size(); r-- > 0;) {
    if (runs[r].ltr) for (auto c : runs[r].ch) Append(out, c);
    else for (size_t k = runs[r].ch.size(); k-- > 0;) Append(out, MirrorBracket(runs[r].ch[k]));
  }
  return out;
}
