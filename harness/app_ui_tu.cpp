// The interface translation unit, built here so the harness can reach the
// font handles and the draw entry the class keeps to itself. Everything the
// real app compiles is compiled, unchanged.
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winreg.h>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "ui/arabic.h"
#include "ui/flags.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/voicefix.h"
#include "core/relays.h"
#include "core/update.h"
#include "core/vpn.h"
#include "core/vpngate.h"
#include "util.h"

#define private public
#include "ui/app_ui.cpp"
#undef private

void HarnessSheetPage(UiRuntime& ui);
int HarnessSheetModeGet();

void HarnessSetFonts(ImFont* caption, ImFont* title, ImFont* mono, ImFont* hero) {
  gCaption = caption;
  gTitle = title;
  gMono = mono;
  gHero = hero;
}

extern double g_harnessTime;

void HarnessSetup(UiRuntime& ui, AppState* st, float scale, int tab, int theme) {
  // A minute of traffic behind the total cards. A fresh process has an empty
  // ring, and its first second draws the whole minute as the current rate: a
  // flat band, which reads as a broken chart in a screenshot.
  g_harnessTime = 30.0;
  g_totalDown.n = g_totalUp.n = 0;
  g_totalDown.head = g_totalUp.head = 0;
  for (int i = 0; i < 120; i++) {
    const double tt = g_harnessTime - (119 - i) * 0.25;
    g_totalDown.push((float)((13.2 + 1.9 * std::sin(tt * 0.55) + 0.5 * std::sin(tt * 2.3)) * 1048576.0));
    g_totalUp.push((float)((470.0 + 90.0 * std::sin(tt * 0.7 + 1.1) + 22.0 * std::sin(tt * 3.1)) * 1024.0));
  }
  ui.st_ = st;
  ui.scale_ = scale;
  ui.tab_ = tab;
  ui.limitsPill_ = st->limitsDemo;
  ui.appliedTheme_ = theme;
  ui.monoFont_ = gMono;
  ui.heroFont_ = gHero;
}

void HarnessDraw(UiRuntime& ui) {
  if (HarnessSheetModeGet()) {
    HarnessSheetPage(ui);
    return;
  }
  ui.draw();
}

#include "sheet.inc"
