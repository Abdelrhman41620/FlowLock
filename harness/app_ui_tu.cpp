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

void HarnessSetup(UiRuntime& ui, AppState* st, float scale, int tab, int theme) {
  ui.st_ = st;
  ui.scale_ = scale;
  ui.tab_ = tab;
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
