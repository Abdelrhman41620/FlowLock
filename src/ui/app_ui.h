#pragma once
#include <string>
#include <vector>
#include <windows.h>
#include "config.h"
#include "core/engine.h"
#include "core/doctor.h"
#include "ui/theme.h"

struct AppState {
  Config* cfg = nullptr;
  Engine* eng = nullptr;
  bool engineOk = false;
  std::string engineErr;
  int startTab = 0;
  bool driverOff = false;   // user chose to run without the driver
  bool lightMode = false;   // no driver: firewall blocks and QoS upload limits
  int demoDoctor = 0;       // CI only: draw the Doctor with fixed demo numbers (scenario 1 or 2)
  int vfPreview = 0;          // CI only: preset Voice Fix download state (2=confirm, 4=downloading, 6=ready)
  int vpnDemo = 0;            // CI only: preview a VPN tab state (1=ready, 2=connecting, 3=connected)
  int vpnList = 0;            // CI only: open the VPN country list on the first frame
  int autoDoctor = 0;       // seconds; >0 starts a test at launch (CI screenshots)
};

void SetAutostart(bool on);

class UiRuntime {
 public:
  // Creates the window + Direct3D + ImGui. Returns false on failure.
  bool create(HINSTANCE inst, AppState* st);
  // Frees everything the interface used (window, GPU objects, fonts).
  void destroy();
  bool alive() const { return hwnd_ != nullptr; }
  bool wantsClose() const { return closeRequested_; }
  HWND hwnd() const { return hwnd_; }
  void frame();
  void focus();
  // used by the window procedure
  void onResize(UINT w, UINT h);
  void requestClose() { closeRequested_ = true; }
  bool minimized() const { return minimized_; }
  void setMinimized(bool m) { minimized_ = m; }

 private:
  void draw();
  void drawTopBar();
  void drawRail(float w, float h);
  void drawApps();
  void drawAppsTable(const Theme& t, int lang, bool showAll, float w, float h, float rowH);
  void drawPingHero(const Theme& t, int lang, float w, float h, int threshold);
  void drawPingChart(const Theme& t, float w, float h, float threshold);
  void drawGame();
  void drawPing();
  void drawDoctor();
  void drawFeatures();
  void drawSettings();
  void drawAbout();
  void drawVoiceFix();
  void drawVpn();
  bool createDevice();
  void createRtv();

  HWND hwnd_ = nullptr;
  HINSTANCE inst_ = nullptr;
  AppState* st_ = nullptr;
  void* dev_ = nullptr;
  void* ctx_ = nullptr;
  void* sc_ = nullptr;
  void* rtv_ = nullptr;
  UINT pendW_ = 0, pendH_ = 0;
  bool closeRequested_ = false;
  bool minimized_ = false;
  float scale_ = 1.0f;
  // Faces the mock needs beyond the 17px body: a mono for every number it
  // sets in Noto Sans Mono, and a large face for the ping reading.
  ImFont* monoFont_ = nullptr;
  ImFont* heroFont_ = nullptr;
  int tab_ = 0;
  Doctor doctor_;
  int appliedTheme_ = -1;
  int appliedLang_ = -1;
  double lastRows_ = -1;
  std::vector<ProcRow> rows_;
  char manualGame_[128] = {0};
  char manualAllow_[128] = {0};
};
