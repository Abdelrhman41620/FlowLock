// Screenshot harness: draws the real interface with the real ImGui code into a
// memory buffer and writes a PNG. No Windows, no GPU.
//
//   harness/shot --tab 0 --theme 0 --lang 1 --scale 2 --out /tmp/a.png
//
// The window the app opens is 1040x680 at scale 1; the harness multiplies both
// the window and the UI scale, so a shot at --scale 2 is the same layout at
// double the pixels.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <string>
#include <vector>
#include "backend.h"
#include "config.h"
#include "core/doctor.h"
#include "core/stats.h"
#include "imgui.h"
#include "ui/arabic.h"
#include "ui/appicons.h"
#include "ui/theme.h"
#include "windows.h"

#include "raster.h"
#include "ui/app_ui.h"

// Provided by harness/app_ui_tu.cpp, which compiles the real interface unit.
void HarnessSetFonts(ImFont* caption, ImFont* title, ImFont* mono, ImFont* hero);
void HarnessSetup(UiRuntime& ui, AppState* st, float scale, int tab, int theme);
void HarnessDraw(UiRuntime& ui);
void HarnessSheetMode(int mode);

extern double g_harnessTime;

namespace {

ImFont* AddFace(const char* latin, const char* arabic, float px, bool mergeArabic) {
  ImGuiIO& io = ImGui::GetIO();
  static const ImWchar arRanges[] = {0x0600, 0x06FF, 0xFB50, 0xFDFF, 0xFE70, 0xFEFF, 0};
  static const ImWchar latRanges[] = {0x0020, 0x00FF, 0x2000, 0x27BF, 0};
  ImFont* f = latin ? io.Fonts->AddFontFromFileTTF(latin, px, nullptr, latRanges)
                    : io.Fonts->AddFontDefault();
  if (!f) f = io.Fonts->AddFontDefault();
  if (mergeArabic && arabic) {
    ImFontConfig mc;
    mc.MergeMode = true;
    ImFont* m = io.Fonts->AddFontFromFileTTF(arabic, px, &mc, arRanges);
    if (std::getenv("HARNESS_DEBUG"))
      std::printf("addface %s %.0f -> %p merge %s -> %p fonts=%d\n", latin, px, (void*)f, arabic, (void*)m,
                  io.Fonts->Fonts.Size);
  }
  return f;
}

}  // namespace

int main(int argc, char** argv) {
  // Optional synthetic click, in the pixels of the finished image: a control
  // that draws correctly can still be dead to the mouse, and only a click says
  // which. Prints the rules afterwards so the answer is in the output.
  float clickX = -1.f, clickY = -1.f;
  int speedDemo = 0;
  int stMode = 0;
  int tab = 0, theme = 0, lang = 1, frames = 90, w = 1040, h = 680;
  float scale = 2.0f;
  const char* out = "/tmp/shot.png";
  const char* caption = nullptr;
  const char* latin = "assets/fonts/Inter-Regular.ttf";
  const char* arabic = "assets/fonts/NotoSansArabic-Regular.ttf";
  int sheet = 0, limitsPill = 0, vpnDemo = 0, bannerDemo = 0, doctorDemo = 0, vfPreview = 0;
  bool firstRun = false, showAll = true, emptyRows = false;
  for (int i = 1; i < argc; i++) {
    auto val = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
    if (!std::strcmp(argv[i], "--tab")) tab = std::atoi(val());
    else if (!std::strcmp(argv[i], "--theme")) theme = std::atoi(val());
    else if (!std::strcmp(argv[i], "--lang")) lang = std::atoi(val());
    else if (!std::strcmp(argv[i], "--scale")) scale = (float)std::atof(val());
    else if (!std::strcmp(argv[i], "--frames")) frames = std::atoi(val());
    else if (!std::strcmp(argv[i], "--w")) w = std::atoi(val());
    else if (!std::strcmp(argv[i], "--h")) h = std::atoi(val());
    else if (!std::strcmp(argv[i], "--out")) out = val();
    else if (!std::strcmp(argv[i], "--latin")) latin = val();
    else if (!std::strcmp(argv[i], "--arabic")) arabic = val();
    else if (!std::strcmp(argv[i], "--limits")) limitsPill = std::atoi(val());
    else if (!std::strcmp(argv[i], "--vpn")) vpnDemo = std::atoi(val());
    else if (!std::strcmp(argv[i], "--banner")) bannerDemo = std::atoi(val());
    else if (!std::strcmp(argv[i], "--doctor")) doctorDemo = std::atoi(val());
    else if (!std::strcmp(argv[i], "--vf")) vfPreview = std::atoi(val());
    else if (!std::strcmp(argv[i], "--first-run")) firstRun = true;
    else if (!std::strcmp(argv[i], "--hide-system")) showAll = false;
    else if (!std::strcmp(argv[i], "--empty")) emptyRows = true;
    else if (!std::strcmp(argv[i], "--sheet")) sheet = std::atoi(val());
    else if (!std::strcmp(argv[i], "--caption")) caption = val();
    else if (!std::strcmp(argv[i], "--iconpx")) g_appIconPx = std::atoi(val());
    else if (!std::strcmp(argv[i], "--click")) std::sscanf(val(), "%f,%f", &clickX, &clickY);
    else if (!std::strcmp(argv[i], "--speed-demo")) speedDemo = std::atoi(val());
    else if (!std::strcmp(argv[i], "--st-mode")) stMode = std::atoi(val());
  }

  Config cfg;
  cfg.lang = lang;
  cfg.theme = theme;
  cfg.showAll = showAll;
  cfg.gameMode = true;
  cfg.strictCut = false;
  cfg.overlay = true;
  cfg.pingGuard = true;
  cfg.osd = true;
  cfg.pingThreshold = 15;
  cfg.bgLimitKB = 64;
  // Save Mode, scripted so its page can be looked at in both languages: on,
  // holding everything back to 64 KB/s, with one program at full speed.
  cfg.saverOn = true;
  // The second mode, so its page can be looked at in both languages too.
  cfg.saverMode = std::getenv("FLOWLOCK_FAKE_CHOKE") ? 1 : 0;
  cfg.chokeKeep = {"obs64.exe"};
  cfg.saverSlowKB = 64;
  cfg.saverLevel = 1;
  cfg.saverKeep = {"discord.exe"};
  cfg.games = {"valorant-win64-shipping.exe", "fortnite.exe"};
  cfg.allow = {"discord.exe", "chrome.exe"};
  cfg.rules["chrome.exe"] = Rule{512, 128, false};
  cfg.rules["steam.exe"] = Rule{2048, 0, false};
  cfg.rules["epicgameslauncher.exe"] = Rule{0, 0, true};
  cfg.lineTestMode = stMode;

  // A non-null pointer makes the backend report itself local rather than a
  // service client, which is what the drawing code branches on.
  Backend backend(reinterpret_cast<Engine*>(1));
  AppState st;
  st.cfg = &cfg;
  st.eng = &backend;
  st.engineOk = true;
  st.startTab = tab;
  st.limitsDemo = limitsPill;
  st.speedDemo = speedDemo;
  st.vpnDemo = vpnDemo;
  st.bannerDemo = bannerDemo;
  st.demoDoctor = doctorDemo;
  st.vfPreview = vfPreview;
  st.firstRun = firstRun;

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = ImVec2((float)w * scale, (float)h * scale);
  io.DeltaTime = 1.0f / 60.0f;
  const float s = (float)scale;
  const float fs = 15.0f * s;
  ImFont* base = AddFace(latin, arabic, fs, true);
  ImFont* cap = AddFace(latin, arabic, 12.0f * s, true);
  ImFont* title = AddFace("assets/fonts/Inter-SemiBold.ttf", "assets/fonts/NotoSansArabic-SemiBold.ttf", 20.0f * s, true);
  ImFont* mono = AddFace(latin, arabic, fs, true);
  ImFont* hero = AddFace(latin, arabic, 42.0f * s, true);
  (void)base;
  unsigned char* pixels = nullptr;
  int aw = 0, ah = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &aw, &ah);
  io.Fonts->SetTexID((ImTextureID)(intptr_t)1);
  if (std::getenv("HARNESS_DEBUG")) {
    for (int i = 0; i < io.Fonts->Fonts.Size; i++) {
      ImFont* f = io.Fonts->Fonts[i];
      const ImFontGlyph* g1 = f->FindGlyph((ImWchar)0xFE8D);
      const ImFontGlyph* g2 = f->FindGlyph((ImWchar)0x41);
      std::printf("font %d size=%.1f glyphs=%d ar=%s latin=%s\n", i, f->FontSize, f->Glyphs.Size,
                  g1 && g1 != f->FallbackGlyph ? "yes" : "NO", g2 && g2 != f->FallbackGlyph ? "yes" : "NO");
    }
    std::printf("atlas %dx%d\n", aw, ah);
  }

  ApplyTheme(theme, s);

  HarnessSetFonts(cap, title, mono, hero);
  HarnessSheetMode(sheet);
  UiRuntime ui;
  HarnessSetup(ui, &st, s, tab, theme);

  RasterTarget rt;
  rt.w = (int)io.DisplaySize.x;
  rt.h = (int)io.DisplaySize.y;
  rt.px.assign((size_t)rt.w * rt.h * 4, 0);
  const Theme& t = GetTheme(theme);
  if (std::getenv("HARNESS_DEBUG")) std::printf("theme %d %s bg=%.3f,%.3f,%.3f card=%.3f,%.3f,%.3f\n", theme, t.name, t.bg.x, t.bg.y, t.bg.z, t.card.x, t.card.y, t.card.z);
  for (size_t i = 0; i < rt.px.size(); i += 4) {
    rt.px[i] = 255;
    rt.px[i+1] = 0;
    rt.px[i+2] = 255;
    rt.px[i + 3] = 255;
  }

  for (int f = 0; f < frames; f++) {
    g_harnessTime = 30.0 + (double)f / 60.0;
    if (clickX >= 0) {
      io.AddMousePosEvent(clickX, clickY);
      if (f == frames / 2) io.AddMouseButtonEvent(0, true);
      if (f == frames / 2 + 1) io.AddMouseButtonEvent(0, false);
    }
    ImGui::NewFrame();
    if (caption) {
      // A caption strip for the review set: the same shaped Arabic and the same
      // faces the interface uses, so the lettering matches the screens.
      ImDrawList* dl = ImGui::GetForegroundDrawList();
      dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(10, 15, 22, 255));
      const std::string shaped = ShapeArabicUtf8(caption);
      const float fs2 = 34.0f * s;
      const ImVec2 ts = base->CalcTextSizeA(fs2, FLT_MAX, 0, shaped.c_str());
      dl->AddText(base, fs2,
                  ImVec2(io.DisplaySize.x - 32 * s - ts.x, (io.DisplaySize.y - ts.y) * 0.5f),
                  IM_COL32(127, 227, 192, 255), shaped.c_str());
    } else {
      HarnessDraw(ui);
    }
    ImGui::Render();
    if (f == frames - 1) RasterizeDrawData(ImGui::GetDrawData(), rt, pixels, aw, ah);
  }
  if (clickX >= 0) {
    // What the click actually did, in the config the interface writes to.
    std::printf("HARNESS gameMode=%d showAll=%d\n", (int)cfg.gameMode, (int)cfg.showAll);
    for (const auto& kv : cfg.rules)
      std::printf("HARNESS rule %s down=%d up=%d block=%d\n", kv.first.c_str(), kv.second.downKB,
                  kv.second.upKB, (int)kv.second.block);
  }
  bool ok = WritePng(out, rt);
  ImGui::DestroyContext();
  std::printf("%s %s (%dx%d)\n", ok ? "wrote" : "FAILED", out, rt.w, rt.h);
  return ok ? 0 : 1;
}
