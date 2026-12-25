// The components sheet: every element of the design drawn by the same code the
// app uses, each one labelled, so the design can be reviewed before the screens
// are all rebuilt. Harness-only: included at the end of app_ui_tu.cpp, in the
// same translation unit as the interface, so the real helpers are used and not
// a copy of them.
//
//   /tmp/shot --sheet 1 --theme 0 --lang 1 --scale 2 --out /tmp/sheet-a.png

namespace {

int g_sheetMode = 0;  // 1 containers, 2 controls

void SheetStage(const Theme& t, ImVec2 size, ImVec2 pos) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(t.bg));
  const bool light = IsLight(t);
  auto orb = [&](float fx, float fy, float radius, ImVec4 col, float peak) {
    const ImVec2 c(pos.x + size.x * fx, pos.y + size.y * fy);
    const int a = (int)(peak * 7.0f + 0.5f);
    const ImU32 u = IM_COL32((int)(col.x * 255), (int)(col.y * 255), (int)(col.z * 255), a);
    const int steps = 14;
    for (int i = 0; i < steps; i++) {
      const float k = 1.0f - (float)i / steps;
      dl->AddCircleFilled(c, radius * (0.30f + 0.70f * k), u, 64);
    }
  };
  orb(0.10f, 0.02f, size.x * 0.62f, ImVec4(0.37f, 0.84f, 0.72f, 1.f), light ? 1.6f : 1.0f);
  orb(0.92f, 0.10f, size.x * 0.58f, ImVec4(0.38f, 0.47f, 0.86f, 1.f), light ? 1.5f : 0.95f);
  orb(0.52f, 1.05f, size.x * 0.66f, ImVec4(0.90f, 0.78f, 0.55f, 1.f), light ? 1.7f : 0.9f);
}

void SheetLabel(const char* text, const Theme& t) {
  const float w = ImGui::GetContentRegionAvail().x;
  SetSize(12.f / 15.f);
  const float tw = ImGui::CalcTextSize(text).x;
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (w - tw));
  ImGui::PushStyleColor(ImGuiCol_Text, Mix(t.text, t.dim, 0.45f));
  ImGui::TextUnformatted(text);
  ImGui::PopStyleColor();
  SetSize(1.0f);
}

void SheetCellBegin(const char* id, ImVec2 pos, ImVec2 size, const Theme& t, float scale) {
  // A hairline around each cell: a spec sheet reads as a grid of samples, not
  // as loose parts floating on the stage.
  ImGui::GetWindowDrawList()->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y),
                                      ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.card, 0.86f)), 12 * scale,
                                      0, 1.0f);
  ImGui::SetCursorScreenPos(pos);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 6));
  ImGui::BeginChild(id, size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
}

void SheetCellEnd() {
  ImGui::EndChild();
  ImGui::PopStyleVar(2);
}

// A row of a list, the way the Apps screen draws one: name at the reading edge,
// its number in mono, and a chip at the far end. `hover` paints the wash.
void SheetRow(const char* name, const char* rate, const char* chip, ImVec4 chipCol, const Theme& t,
              float scale, bool hover, bool flat) {
  const float w = ImGui::GetContentRegionAvail().x;
  const float h = 34 * scale;
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (hover) {
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.dim, 0.12f)),
                      10 * scale);
  }
  // A trace stub on the reading-start side, so the row's shape matches the
  // Apps screen's rows.
  const float traceW = 120 * scale;
  ImVec2 t0(gRtl ? p.x + 8 * scale : p.x + w - traceW - 8 * scale, p.y + 8 * scale);
  ImVec2 t1(t0.x + traceW, p.y + h - 8 * scale);
  DrawTrace(dl, t0, t1, flat ? 0.0f : 0.7f, 0.6, flat ? IM_COL32(150, 160, 158, 160) : IM_COL32(110, 231, 200, 220),
            flat, 1.4f * scale, gRtl);
  // The name and the number, right to left.
  const float nameX = gRtl ? (p.x + w - 12 * scale) : (p.x + 12 * scale);
  SetSize(1.0f);
  const float nameW = ImGui::CalcTextSize(name).x;
  dl->AddText(ImVec2(gRtl ? nameX - nameW : nameX, p.y + 8 * scale),
              ImGui::ColorConvertFloat4ToU32(t.text), name);
  if (chip) {
    SetSize(12.f / 15.f);
    const float cw = ImGui::CalcTextSize(chip).x + 20 * scale;
    const float ch = 20 * scale;
    ImVec2 cp(gRtl ? nameX - nameW - cw - 10 * scale : nameX + nameW + 10 * scale, p.y + (h - ch) * 0.5f);
    dl->AddRectFilled(cp, ImVec2(cp.x + cw, cp.y + ch), ImGui::ColorConvertFloat4ToU32(chipCol), ch * 0.5f);
    dl->AddText(ImVec2(cp.x + 10 * scale, cp.y + (ch - ImGui::GetTextLineHeight()) * 0.5f),
                ImGui::ColorConvertFloat4ToU32(Mix(t.text, chipCol, 0.35f)), chip);
    SetSize(1.0f);
  }
  if (rate) {
    ImFont* mono = gMono;
    if (mono) ImGui::PushFont(mono);
    SetSize(12.f / 15.f);
    const float rw = ImGui::CalcTextSize(rate).x;
    dl->AddText(ImVec2(gRtl ? (p.x + traceW + 16 * scale) : (p.x + w - traceW - 16 * scale - rw),
                       p.y + 9 * scale),
                ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.text, 0.25f)), rate);
    SetSize(1.0f);
    if (mono) ImGui::PopFont();
  }
  ImGui::Dummy(ImVec2(w, h));
}

void SheetCard(const Theme& t, float scale, float w) {
  CardBeginAuto("##scard", w, t, scale);
  CardTitle(ShapeArabicUtf8("بطاقة").c_str(), ShapeArabicUtf8("10 عمليات").c_str(), t, scale);
  SheetRow("chrome.exe", "2.51 MB/s", nullptr, t.accent, t, scale, false, false);
  RowSep(scale);
  SheetRow("steam.exe", "1.90 MB/s", nullptr, t.accent, t, scale, false, false);
  RowSep(scale);
  SheetRow("discord.exe", "143 KB/s", nullptr, t.accent, t, scale, false, false);
  CardEnd();
}

void SheetPanel(const Theme& t, float scale, float w) {
  CardBeginAuto("##spanel", w, t, scale);
  CardTitle(ShapeArabicUtf8("بطاقة فيها لوحة").c_str(), ShapeArabicUtf8("12 ms").c_str(), t, scale);
  ImGui::PushStyleColor(ImGuiCol_ChildBg, Mix(t.card, t.bg, 0.55f));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12 * scale);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * scale, 14 * scale));
  ImGui::BeginChild("##inner", ImVec2(0, 92 * scale), ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar);
  Txt(ShapeArabicUtf8("لوحة داخلية").c_str());
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  SetSize(12.f / 15.f);
  TxtWrap(ShapeArabicUtf8("سطح أغمق داخل البطاقة، لنصوص ثانوية أو تفاصيل عنصر.").c_str());
  SetSize(1.0f);
  ImGui::PopStyleColor();
  ImGui::EndChild();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor();
  CardEnd();
}

void SheetDialog(const Theme& t, float scale, float w, float h) {
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  // The backdrop the dialog sits on: the stage, dimmed by the modal.
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(0, 0, 0, 90), 12 * scale);
  const float dw = w * 0.74f, dh = h * 0.74f;
  ImVec2 d0(p.x + (w - dw) * 0.5f, p.y + (h - dh) * 0.5f);
  ImVec2 d1(d0.x + dw, d0.y + dh);
  dl->AddRectFilled(d0, d1, ImGui::ColorConvertFloat4ToU32(Mix(t.card, t.bg, 0.05f)), 16 * scale);
  dl->AddRect(d0, d1, ImGui::ColorConvertFloat4ToU32(CardEdge(t)), 16 * scale, 0, 1.0f);
  const float pad = 18 * scale;
  SetSize(15.f / 15.f);
  const std::string titleS = ShapeArabicUtf8("حذف التطبيق؟");
  const char* title = titleS.c_str();
  const float tw = ImGui::CalcTextSize(title).x;
  dl->AddText(ImVec2(d1.x - pad - tw, d0.y + pad), ImGui::ColorConvertFloat4ToU32(t.text), title);
  SetSize(12.f / 15.f);
  const std::string bodyS = ShapeArabicUtf8("سيتوقف الحد عن العمل على هذا التطبيق.");
  const char* body = bodyS.c_str();
  const float bw = ImGui::CalcTextSize(body).x;
  dl->AddText(ImVec2(d1.x - pad - bw, d0.y + pad + 26 * scale),
              ImGui::ColorConvertFloat4ToU32(t.dim), body);
  SetSize(1.0f);
  // Two actions, reading order from the right: the quiet one first, the accent
  // one at the far end.
  const float bh = 32 * scale;
  const float by = d1.y - pad - bh;
  const std::string cancelS = ShapeArabicUtf8("إلغاء");
  const std::string okS = ShapeArabicUtf8("حذف");
  const char* cancel = cancelS.c_str();
  const char* ok = okS.c_str();
  SetSize(1.0f);
  float cw = ImGui::CalcTextSize(cancel).x + 32 * scale;
  float ow = ImGui::CalcTextSize(ok).x + 32 * scale;
  ImVec2 o1(d1.x - pad, by + bh), o0(d1.x - pad - ow, by);
  dl->AddRectFilled(o0, o1, ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.dim, 0.14f)), bh * 0.5f);
  dl->AddText(ImVec2(o0.x + 16 * scale, o0.y + (bh - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(t.text), ok);
  ImVec2 c1(o0.x - 8 * scale, by + bh), c0(c1.x - cw, by);
  dl->AddRect(c0, c1, ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.card, 0.4f)), bh * 0.5f, 0, 1.0f);
  dl->AddText(ImVec2(c0.x + 16 * scale, c0.y + (bh - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.text, 0.3f)), cancel);
  ImGui::Dummy(ImVec2(w, h));
}

void SheetSwitch(const Theme& t, float scale) {
  bool a = true, b = false;
  Toggle("##swa", &a, t);
  ImGui::SameLine(0, 14 * scale);
  ImGui::AlignTextToFramePadding();
  TxtEnd(ShapeArabicUtf8("شغال").c_str());
  Toggle("##swb", &b, t);
  ImGui::SameLine(0, 14 * scale);
  ImGui::AlignTextToFramePadding();
  TxtEnd(ShapeArabicUtf8("متوقف").c_str());
}

void SheetLimitBox(const Theme& t, float scale) {
  static char buf[16] = "64";
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 56 * scale);
  ItemRight(ImGui::GetContentRegionAvail().x - 56 * scale);
  ImGui::InputText("##lim", buf, sizeof buf);
  ImGui::SameLine(0, 8 * scale);
  ImGui::AlignTextToFramePadding();
  ImGui::PushStyleColor(ImGuiCol_Text, t.dim);
  SetSize(12.f / 15.f);
  ImGui::TextUnformatted("KB/s");
  SetSize(1.0f);
  ImGui::PopStyleColor();
}

void SheetChips(const Theme& t, float scale) {
  const std::string names[4] = {ShapeArabicUtf8("وضع الألعاب"), ShapeArabicUtf8("محدود"),
                                ShapeArabicUtf8("مسموح"), ShapeArabicUtf8("محجوب")};
  ImVec4 cols[4] = {t.accent, t.accent2, t.good, t.danger};
  // Pill's own width, so a pair can be placed against the reading edge.
  auto pillW = [&](const std::string& txt) {
    const float k = ImGui::GetFontSize() / 13.f;
    return ImGui::CalcTextSize(txt.c_str()).x + 30.f * k;
  };
  const float gap = 8 * scale;
  for (int i = 0; i < 4; i++) {
    ImGui::PushID(i);
    const float rowW = (i % 2 == 0) ? pillW(names[i]) + gap + pillW(names[i + 1]) : 0.f;
    if (i % 2 == 0) ItemRight(rowW);
    Pill(names[i].c_str(), ImVec4(cols[i].x, cols[i].y, cols[i].z, IsLight(t) ? 0.18f : 0.16f),
         Mix(t.text, cols[i], 0.45f));
    ImGui::PopID();
    if (i % 2 == 0) ImGui::SameLine(0, gap);
  }
}

void SheetButtons(const Theme& t, float scale) {
  const float k = ImGui::GetFontSize() / 13.f;
  const float w1 = ImGui::CalcTextSize(ShapeArabicUtf8("تطبيق").c_str()).x + 28 * scale;
  const float w2 = ImGui::CalcTextSize(ShapeArabicUtf8("إلغاء").c_str()).x + 32.f * k;
  const float w3 = ImGui::CalcTextSize(ShapeArabicUtf8("إزالة").c_str()).x + 16 * scale;
  const float gap = 10 * scale;
  ItemRight(w1 + w2 + w3 + gap * 2);
  ImGui::PushStyleColor(ImGuiCol_Button, t.accent);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Mix(t.accent, t.text, 0.12f));
  ImGui::PushStyleColor(ImGuiCol_Text, Tokens(t).onText);
  ImGui::Button(ShapeArabicUtf8("تطبيق").c_str(), ImVec2(0, 32 * scale));
  ImGui::PopStyleColor(3);
  ImGui::SameLine(0, 10 * scale);
  GhostPill(ShapeArabicUtf8("إلغاء").c_str(), t);
  ImGui::SameLine(0, 10 * scale);
  ImGui::SmallButton(ShapeArabicUtf8("إزالة").c_str());
}

void SheetSeg(const Theme& t, float scale) {
  static int v = 1;
  const std::string l0 = ShapeArabicUtf8("منخفض"), l1 = ShapeArabicUtf8("عادي");
  const std::string l2 = ShapeArabicUtf8("عالي"), l3 = ShapeArabicUtf8("أقصى");
  const char* labels[4] = {l0.c_str(), l1.c_str(), l2.c_str(), l3.c_str()};
  Seg4("##seg", &v, t, scale, labels);
}

void SheetChart(const Theme& t, float scale, float w, float h) {
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.cardHi, t.bg, 0.3f)),
                    10 * scale);
  // Two traces, one live and one blocked: the screen's signature in one box.
  const float half = (h - 12 * scale) * 0.5f;
  ImVec2 a0(p.x + 12 * scale, p.y + 6 * scale), a1(p.x + w - 12 * scale, p.y + 6 * scale + half);
  ImVec2 b0(p.x + 12 * scale, a1.y + 2 * scale), b1(p.x + w - 12 * scale, p.y + h - 6 * scale);
  DrawTrace(dl, a0, a1, 0.8f, 0.4, IM_COL32(110, 231, 200, 230), false, 1.6f * scale, gRtl);
  DrawTrace(dl, b0, b1, 0.0f, 0.0, IM_COL32(150, 160, 158, 190), true, 1.4f * scale, gRtl);
  ImGui::Dummy(ImVec2(w, h));
}

void SheetHover(const Theme& t, float scale, float w) {
  SheetRow("chrome.exe", nullptr, nullptr, t.accent, t, scale, false, false);
  SheetRow("chrome.exe", nullptr, nullptr, t.accent, t, scale, true, false);
}

void SheetScroll(const Theme& t, float scale, float h) {
  const float w = ImGui::GetContentRegionAvail().x;
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float tw = 6 * scale;
  const float x = gRtl ? p.x + w - tw - 2 * scale : p.x + 2 * scale;
  dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + tw, p.y + h), ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.card, 0.82f)),
                    tw * 0.5f);
  const float th = h * 0.42f;
  dl->AddRectFilled(ImVec2(x, p.y + h * 0.16f), ImVec2(x + tw, p.y + h * 0.16f + th),
                    ImGui::ColorConvertFloat4ToU32(Mix(t.dim, t.text, 0.35f)), tw * 0.5f);
  ImGui::Dummy(ImVec2(w, h));
}

void DrawOverlaySheet(const Theme& t, float scale, ImVec2 origin, ImVec2 size);

void DrawSheetPage(const Theme& t, float scale, int mode) {
  ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->Pos);
  ImGui::SetNextWindowSize(vp->Size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::Begin("##sheet", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
  ImGui::PopStyleVar(2);
  SheetStage(t, vp->Size, vp->Pos);
  const float padX = 32 * scale, padTop = 26 * scale;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  SetSize(20.f / 15.f);
  const std::string titleS = mode == 1 ? ShapeArabicUtf8("المكوّنات · الحاويات")
                              : mode == 2 ? ShapeArabicUtf8("المكوّنات · العناصر")
                              : mode == 4 ? ShapeArabicUtf8("إثبات الخط")
                                          : ShapeArabicUtf8("الطبقة داخل اللعبة");
  const char* title = titleS.c_str();
  const float tw = ImGui::CalcTextSize(title).x;
  dl->AddText(ImVec2(vp->Pos.x + vp->Size.x - padX - tw, vp->Pos.y + padTop),
              ImGui::ColorConvertFloat4ToU32(t.text), title);
  SetSize(12.f / 15.f);
  const std::string subS = mode == 3 ? ShapeArabicUtf8("مقترح · لم يُنفَّذ بعد · يُرسم فوق اللعبة")
                          : mode == 4 ? ShapeArabicUtf8("المقاسات الثلاثة · العربية تحت الإنجليزية")
                                     : ShapeArabicUtf8("زجاج هادئ · كل عنصر بحالته الفعلية");
  const char* sub = subS.c_str();
  const float sw = ImGui::CalcTextSize(sub).x;
  dl->AddText(ImVec2(vp->Pos.x + vp->Size.x - padX - sw, vp->Pos.y + padTop + 30 * scale),
              ImGui::ColorConvertFloat4ToU32(t.dim), sub);
  SetSize(1.0f);

  const float top = padTop + 62 * scale;
  const float left = padX;
  const float right = vp->Pos.x + vp->Size.x - padX;
  const float availW = right - left;
  const float availH = vp->Pos.y + vp->Size.y - top - 24 * scale;
  gRtl = true;

  if (mode == 3) {
    DrawOverlaySheet(t, scale, ImVec2(vp->Pos.x, vp->Pos.y), vp->Size);
    ImGui::End();
    return;
  }
  if (mode == 4) {
    // Type proof: the three sizes the interface uses, each set in both
    // scripts one above the other, so the Arabic and the Latin can be judged
    // against each other instead of against a description.
    struct Proof { const char* cap; const char* key; float s; };
    const Proof pf[3] = {{"عنوان · 20", "game", 20.f / 15.f},
                         {"نص · 15", "allow_hint", 1.0f},
                         {"تعليق · 12", "games_list", 12.f / 15.f}};
    const char* lat[3] = {"Game Mode",
                          "Discord is allowed by default. Add anything else that has to stay online while you play.",
                          "Games to watch for"};
    float y = top;
    for (int i = 0; i < 3; i++) {
      SetSize(12.f / 15.f);
      const std::string capS = ShapeArabicUtf8(pf[i].cap);
      dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                  ImVec2(right - ImGui::CalcTextSize(capS.c_str()).x, y),
                  ImGui::ColorConvertFloat4ToU32(t.dim), capS.c_str());
      y += ImGui::GetTextLineHeight() + 8 * scale;
      SetSize(pf[i].s);
      const char* ar = Tr(pf[i].key, 1);
      dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                  ImVec2(right - ImGui::CalcTextSize(ar).x, y),
                  ImGui::ColorConvertFloat4ToU32(t.text), ar);
      y += ImGui::GetTextLineHeight() + 6 * scale;
      dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(left, y),
                  ImGui::ColorConvertFloat4ToU32(t.text), lat[i]);
      y += ImGui::GetTextLineHeight() + 26 * scale;
      SetSize(1.0f);
    }
    ImGui::End();
    return;
  }
  if (mode == 1) {
    const float gap = 18 * scale;
    const float cw = (availW - gap) * 0.5f, chh = (availH - gap) * 0.5f;
    // Reading order: the first cell sits at the right.
    const float xs[2] = {right - cw, left};
    const float ys[2] = {top, top + chh + gap};
    SheetCellBegin("##c1", ImVec2(xs[0], ys[0]), ImVec2(cw, chh), t, scale);
    SheetLabel(ShapeArabicUtf8("البطاقة").c_str(), t);
    SheetCard(t, scale, cw);
    SheetCellEnd();

    SheetCellBegin("##c2", ImVec2(xs[1], ys[0]), ImVec2(cw, chh), t, scale);
    SheetLabel(ShapeArabicUtf8("اللوحة الداخلية").c_str(), t);
    SheetPanel(t, scale, cw);
    SheetCellEnd();

    SheetCellBegin("##c3", ImVec2(xs[0], ys[1]), ImVec2(cw, chh), t, scale);
    SheetLabel(ShapeArabicUtf8("الصف · عادي، مرور المؤشر، محجوب").c_str(), t);
    CardBeginAuto("##srows", cw, t, scale);
    SheetRow("chrome.exe", "2.51 MB/s", ShapeArabicUtf8("مسموح").c_str(),
             ImVec4(t.good.x, t.good.y, t.good.z, 0.16f), t, scale, false, false);
    RowSep(scale);
    SheetRow("steam.exe", "1.90 MB/s", ShapeArabicUtf8("محدود").c_str(),
             ImVec4(t.accent2.x, t.accent2.y, t.accent2.z, 0.16f), t, scale, true, false);
    RowSep(scale);
    SheetRow("epic.exe", "0 KB/s", ShapeArabicUtf8("محجوب").c_str(),
             ImVec4(t.danger.x, t.danger.y, t.danger.z, 0.16f), t, scale, false, true);
    CardEnd();
    SheetCellEnd();

    SheetCellBegin("##c4", ImVec2(xs[1], ys[1]), ImVec2(cw, chh), t, scale);
    SheetLabel(ShapeArabicUtf8("الحوار").c_str(), t);
    SheetDialog(t, scale, cw, chh - 24 * scale);
    SheetCellEnd();
  } else {
    const float gap = 16 * scale;
    const float cw = (availW - gap * 2) / 3.f;
    const float chh = (availH - gap * 2) / 3.f;
    float xs[3] = {right - cw, right - cw * 2 - gap, left};
    float ys[3] = {top, top + chh + gap, top + (chh + gap) * 2};
    struct Cell {
      const char* id;
      const char* label;
      int col, row;
    };
    const Cell cells[9] = {
        {"##k1", "المفتاح", 0, 0},
        {"##k2", "صندوق الحد", 1, 0},
        {"##k3", "الشرائح", 2, 0},
        {"##k4", "الأزرار", 0, 1},
        {"##k5", "المحدد المقطعي", 1, 1},
        {"##k6", "الرسم الصغير", 2, 1},
        {"##k7", "الحالة الفارغة", 0, 2},
        {"##k8", "شريط التمرير", 1, 2},
        {"##k9", "وهج مرور المؤشر", 2, 2},
    };
    for (int i = 0; i < 9; i++) {
      const Cell& c = cells[i];
      SheetCellBegin(c.id, ImVec2(xs[c.col], ys[c.row]), ImVec2(cw, chh), t, scale);
      SheetLabel(ShapeArabicUtf8(c.label).c_str(), t);
      const float innerW = cw;
      switch (i) {
        case 0: SheetSwitch(t, scale); break;
        case 1: SheetLimitBox(t, scale); break;
        case 2: SheetChips(t, scale); break;
        case 3: SheetButtons(t, scale); break;
        case 4: SheetSeg(t, scale); break;
        case 5: SheetChart(t, scale, innerW, chh - 30 * scale); break;
        case 6:
          EmptyState(ShapeArabicUtf8("لا توجد تطبيقات بعد").c_str(),
                     ShapeArabicUtf8("شغّل أي تطبيق ليظهر هنا مع سرعته الحالية.").c_str(), t, scale);
          break;
        case 7: SheetScroll(t, scale, chh - 30 * scale); break;
        default: SheetHover(t, scale, innerW); break;
      }
      SheetCellEnd();
    }
  }
  ImGui::End();
}

}  // namespace

void HarnessSheetMode(int mode) { g_sheetMode = mode; }

void HarnessSheetPage(UiRuntime& ui) {
  int theme = 0;
  {
    std::lock_guard<std::mutex> lk(ui.st_->cfg->m);
    theme = ui.st_->cfg->theme;
  }
  const Theme& t = GetTheme(theme);
  gRtl = true;
  DrawSheetPage(t, ui.scale_, g_sheetMode);
}

int HarnessSheetModeGet() { return g_sheetMode; }

// The in-game layer: the overlay panel and the speed read-out, drawn as a
// proposal on the same tokens as the app. Both are painted by GDI over the
// game, not by this interface, so this sheet is what they should look like
// rather than a screenshot of them.
namespace {

void OvRow(ImDrawList* dl, float x, float y, float w, const char* label, const char* value,
           const Theme& t, float scale) {
  const float lineH = ImGui::GetTextLineHeight();
  SetSize(1.0f);
  const float vw = ImGui::CalcTextSize(value).x;
  dl->AddText(ImVec2(x + w - vw, y), ImGui::ColorConvertFloat4ToU32(t.text), value);
  SetSize(12.f / 15.f);
  dl->AddText(ImVec2(x, y + (lineH - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(t.dim), label);
  SetSize(1.0f);
}

void DrawOverlaySheet(const Theme& t, float scale, ImVec2 origin, ImVec2 size) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float pad = 30 * scale;
  const float labelH = 22 * scale;
  // The game behind the layer: an abstract frame, dark enough for both themes
  // to read as a game.
  ImVec2 g0(origin.x + pad, origin.y + labelH + pad);
  ImVec2 g1(origin.x + size.x * 0.62f, origin.y + size.y - pad);
  dl->AddRectFilled(g0, g1, IM_COL32(14, 22, 26, 255), 16 * scale);
  for (int i = 0; i < 5; i++) {
    const float k = (float)i / 5.f;
    dl->AddRectFilled(ImVec2(g0.x + 24 * scale, g0.y + (g1.y - g0.y) * (0.55f + 0.09f * i)),
                      ImVec2(g1.x - 24 * scale, g0.y + (g1.y - g0.y) * (0.60f + 0.09f * i)),
                      IM_COL32(40, 70, 74, 60 + 20 * i), 6 * scale);
  }
  SetSize(12.f / 15.f);
  const std::string gameLbl = ShapeArabicUtf8("اللعبة");
  dl->AddText(ImVec2(g0.x + 18 * scale, g0.y + 14 * scale), IM_COL32(150, 170, 172, 190), gameLbl.c_str());
  SetSize(1.0f);

  // The overlay panel, at the reading corner of the frame.
  const float pw = 300 * scale, ph = 214 * scale;
  ImVec2 p0(g1.x - pw - 18 * scale, g0.y + 18 * scale);
  ImVec2 p1(p0.x + pw, p0.y + ph);
  dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(t.card.x, t.card.y, t.card.z, 0.93f)),
                    16 * scale);
  dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(CardEdge(t)), 16 * scale, 0, 1.0f);
  const float ip = 16 * scale;
  SetSize(13.f / 15.f);
  const std::string ovTitle = ShapeArabicUtf8("وضع الألعاب");
  const float tw = ImGui::CalcTextSize(ovTitle.c_str()).x;
  dl->AddText(ImVec2(p1.x - ip - tw, p0.y + ip), ImGui::ColorConvertFloat4ToU32(t.text), ovTitle.c_str());
  SetSize(1.0f);
  // The state chip, at the far end of the title line.
  const std::string chip = ShapeArabicUtf8("شغال");
  SetSize(12.f / 15.f);
  const float chw = ImGui::CalcTextSize(chip.c_str()).x + 20 * scale, chh = 20 * scale;
  ImVec2 c0(p0.x + ip, p0.y + ip - 2 * scale);
  dl->AddRectFilled(c0, ImVec2(c0.x + chw, c0.y + chh),
                    ImGui::ColorConvertFloat4ToU32(ImVec4(t.good.x, t.good.y, t.good.z, 0.22f)), chh * 0.5f);
  dl->AddText(ImVec2(c0.x + 10 * scale, c0.y + (chh - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.good, 0.4f)), chip.c_str());
  SetSize(1.0f);
  // Rows: the two rates and the ping, which is what he glances at mid-game.
  const char* labels[3] = {"", "", ""};
  (void)labels;
  const std::string lDown = ShapeArabicUtf8("التحميل"), lUp = ShapeArabicUtf8("الرفع"),
                    lPing = ShapeArabicUtf8("البينج");
  float y = p0.y + ip + 34 * scale;
  OvRow(dl, p0.x + ip, y, pw - ip * 2, lDown.c_str(), "14.45 MB/s", t, scale);
  y += 26 * scale;
  OvRow(dl, p0.x + ip, y, pw - ip * 2, lUp.c_str(), "524.0 KB/s", t, scale);
  y += 26 * scale;
  OvRow(dl, p0.x + ip, y, pw - ip * 2, lPing.c_str(), "38 ms", t, scale);
  // The action: stop the game mode without leaving the game.
  const std::string stop = ShapeArabicUtf8("إيقاف وضع الألعاب");
  SetSize(12.f / 15.f);
  const float sw = ImGui::CalcTextSize(stop.c_str()).x + 28 * scale, sh = 30 * scale;
  ImVec2 s0(p1.x - ip - sw, p1.y - ip - sh);
  dl->AddRectFilled(s0, ImVec2(s0.x + sw, s0.y + sh),
                    ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.16f)),
                    sh * 0.5f);
  dl->AddRect(s0, ImVec2(s0.x + sw, s0.y + sh),
              ImGui::ColorConvertFloat4ToU32(ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.45f)), sh * 0.5f,
              0, 1.0f);
  dl->AddText(ImVec2(s0.x + 14 * scale, s0.y + (sh - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(Mix(t.text, t.accent, 0.4f)), stop.c_str());
  SetSize(1.0f);

  // The speed read-out: a pill of digits in the game's own corner.
  const float ox = origin.x + size.x * 0.66f;
  const float ow = size.x - pad - (ox - origin.x);
  SetSize(12.f / 15.f);
  const std::string osdLbl = ShapeArabicUtf8("شريط السرعة داخل اللعبة");
  const float olw = ImGui::CalcTextSize(osdLbl.c_str()).x;
  dl->AddText(ImVec2(origin.x + size.x - pad - olw, origin.y + labelH + pad),
              ImGui::ColorConvertFloat4ToU32(t.dim), osdLbl.c_str());
  SetSize(1.0f);
  ImVec2 o0(origin.x + size.x - pad - 260 * scale, origin.y + labelH + pad + 34 * scale);
  ImVec2 o1(o0.x + 260 * scale, o0.y + 52 * scale);
  dl->AddRectFilled(o0, o1, ImGui::ColorConvertFloat4ToU32(ImVec4(t.card.x, t.card.y, t.card.z, 0.94f)),
                    26 * scale);
  dl->AddRect(o0, o1, ImGui::ColorConvertFloat4ToU32(CardEdge(t)), 26 * scale, 0, 1.0f);
  SetSize(1.35f);
  const std::string osdVal = "14.45";
  const float ovw = ImGui::CalcTextSize(osdVal.c_str()).x;
  const float lh = ImGui::GetTextLineHeight();
  dl->AddText(ImVec2(o1.x - 24 * scale - ovw, o0.y + (52 * scale - lh) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(t.text), osdVal.c_str());
  SetSize(12.f / 15.f);
  const std::string unit = "MB/s";
  const float uw = ImGui::CalcTextSize(unit.c_str()).x;
  dl->AddText(ImVec2(o1.x - 24 * scale - ovw - 8 * scale - uw, o0.y + (52 * scale - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::ColorConvertFloat4ToU32(t.dim), unit.c_str());
  SetSize(1.0f);
  // The arrow that says which direction the number is.
  const ImVec2 ac(o0.x + 26 * scale, o0.y + 26 * scale);
  dl->AddTriangleFilled(ImVec2(ac.x - 7 * scale, ac.y - 6 * scale), ImVec2(ac.x + 7 * scale, ac.y - 6 * scale),
                        ImVec2(ac.x, ac.y + 7 * scale), ImGui::ColorConvertFloat4ToU32(t.accent));
  (void)ow;
}

}  // namespace
