#pragma once
#include <string>
#include <vector>
#include <windows.h>
#include "config.h"
#include "backend.h"
#include "core/stats.h"
#include "core/doctor.h"
#include "ui/theme.h"

struct AppState {
  Config* cfg = nullptr;
  Backend* eng = nullptr;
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
  int limitsDemo = 0;       // CI only: which Limits pill to open (0 priorities, 1 quotas, 2 filters)
  int speedDemo = 0;        // CI only: preset Speed Test state (1 finished, 2 running, 3 failed, 4 never)
  bool firstRun = false;    // no config file existed at launch: show the setup card
  int bannerDemo = 0;       // CI only: force one state banner (1 engine/UAC, 2 light, 3 vpn, 4 panic, 5 first run)
  int updDemo = 0;          // CI only: draw the update card and the rail pulse as if a newer build were waiting
  int winW = 0, winH = 0;   // CI only: window size override (the rail goes icon-only in a narrow one)
  int scrollDemo = 0;       // CI only: scroll a page down this many pixels before its shot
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
  void drawLimits();
  void drawSaveMode();
  void drawSpeedTest();
  void drawHistory();
  void drawSettings();
  void drawAbout();
  void drawUpdateCard(float w, const Theme& t, int lang);
  void drawVoiceFix();
  void drawVpn();
  bool createDevice();
  // Limits and History keep a little state of their own: which of the three
  // Limits cards is showing, which app's history is picked, and the text of a
  // half-filled new row.
  int limitsPill_ = 0;
  bool firstRunClosed_ = false;
  int histApp_ = 0;
  int connFilter_ = 0;
  double histAt_ = -1, connAt_ = -1;
  std::vector<stats::Day> histDays_;
  std::vector<stats::Entry> connRows_;
  std::vector<std::string> histApps_;
  char nqApp_[48] = {0};
  int nqMB_ = 1024;
  int nqAction_ = 2;
  char nrApp_[48] = {0};
  char nrAddr_[40] = {0};
  int nrPort_ = 0, nrLocal_ = 0, nrProto_ = 0, nrDown_ = 0, nrUp_ = 0;
  bool nrBlock_ = false;
  int dragRule_ = -1;
  // What the last export said: the folder it wrote to, or why it could not.
  bool exportOk_ = true;
  std::string exportErr_;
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
  // The Speed Test dial animates itself: the engine owns the measurement, these
  // two only decide how the page moves while it runs and what it shows when it
  // is done. stNeedle_ is the eased needle position, stCollapse_ the crossfade
  // from the dial to the three results.
  float stNeedle_ = 0.f;
  float stCollapse_ = 0.f;
  Doctor doctor_;
  int appliedTheme_ = -1;
  int appliedLang_ = -1;
  double lastRows_ = -1;
  std::vector<ProcRow> rows_;
  char manualGame_[128] = {0};
  char manualNoGame_[128] = {0};
  char manualAllow_[128] = {0};
};
