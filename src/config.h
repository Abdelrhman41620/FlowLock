#pragma once
#include <atomic>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "core/quota.h"
#include "core/connlimit.h"

#define FLOWLOCK_VERSION "2.1.3"
#if __has_include("flowlock_build.h")
#include "flowlock_build.h"
#endif
#ifndef FLOWLOCK_BUILD
#define FLOWLOCK_BUILD "dev"
#endif

struct Rule {
  int downKB = 0;  // 0 = unlimited
  int upKB = 0;
  bool block = false;
};

// %APPDATA%\FlowLock, created if missing. When the engine runs as a Windows
// service this is C:\ProgramData\FlowLock instead, because LocalSystem has a
// different %APPDATA% than the person logged in and both sides must agree.
std::filesystem::path FlowLockDataDir();
void UseMachineStorage(bool on);

struct Config {
  std::mutex m;
  std::map<std::string, Rule> rules;       // key: lowercase exe name
  std::vector<std::string> games;          // lowercase exe names
  // Programs that are never a game, whatever they draw. The built-in list
  // covers what a fullscreen window and a busy GPU cannot tell apart from a
  // game - a browser, a chat client, an Electron app that renders its own UI -
  // and this is the part he can correct himself.
  // The list he sees, seeded with what a fullscreen window and a busy GPU get
  // wrong: his own apps, the browsers, the chat clients and the shell. He can
  // take any of them off it, and the engine's own floor still holds whatever he
  // removes from here.
  std::vector<std::string> gameExclude = {
      "poof.exe",    "vyron.exe",   "vision.exe",  "flowlock.exe", "chrome.exe",
      "msedge.exe",  "firefox.exe", "brave.exe",   "opera.exe",    "vivaldi.exe",
      "discord.exe", "telegram.exe", "whatsapp.exe", "slack.exe",  "steam.exe",
      "steamwebhelper.exe", "epicgameslauncher.exe", "spotify.exe", "code.exe",
      "explorer.exe"};
  std::vector<std::string> allow;          // exe names allowed to stay online in game mode
  int theme = 7;                           // see theme.h (7 = Stealth Glass, the default look)
  int lang = 0;                            // 0 = English, 1 = Arabic
  bool gameMode = true;                    // game mode feature: show the button when a game runs
  int osdLayout = 0;                        // 0 row, 1 stack, 2 grid
  int osdCorner = 0;                        // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
  int osdMask = 95;                         // bits: 1 fps, 2 temp, 4 ram, 8 ping, 16 net, 32 cpu, 64 gpu
  int osdTheme = 0;                         // colour set
  bool osdInGame = true;                    // show the readout over a detected game
  bool autoGameMode = true;                 // turn game mode on by itself when a game owns the screen
  bool strictCut = true;                   // game mode: true = cut everything else, false = slow it down
  bool overlay = true;                     // show the on-screen game-mode button
  // The WebView2 window that shows ui-web. A build made with
  // -DFLOWLOCK_WEB_UI=ON opens into it unless this is turned off: a test build
  // that needs a config file edited before it shows the thing it was built to
  // show is not a test of anything. The shipped ImGui build keeps it off, and
  // the key is written either way so a saved setting still round-trips.
#ifdef FLOWLOCK_WEB_UI
  bool webUi = true;
#else
  bool webUi = false;
#endif
  bool pingGuard = false;
  bool osd = false;
  bool showAll = false;                    // apps table: also list Windows/security processes
  bool autostart = false;
  bool noDriver = false;                   // start without the WinDivert driver (Connection Doctor only)
  bool lightMode = false;                  // no driver: Windows Firewall blocks + QoS upload limits
  std::string vpnMode = "l2tp";           // VPN transport: "l2tp" (Windows dial) or "ovpn" (bundled client, TCP 443)
  // VPN list: VPNGate publishes plain-HTTP mirrors next to the HTTPS host. The
  // list decides which relay carries the traffic, so the mirrors are off unless
  // the user turns them on; the cached list that ships with the installer is the
  // fallback, and it is unauthenticated either way once it is off the wire.
  bool vpnAllowHttpMirrors = false;
  // Priorities (0 Critical, 1 High, 2 Normal, 3 Low). An app not listed is Normal.
  bool prioOn = false;
  std::map<std::string, int> prio;         // key: lowercase exe name
  int lineDownKB = 0;                      // line capacity typed in by the user, 0 = detect it
  int lineUpKB = 0;
  int autoDownKB = 0;                      // what the app learned or measured (KB/s), kept between runs
  int autoUpKB = 0;
  std::vector<quota::Def> quotas;          // data quotas (stage 3)
  std::vector<connlimit::Rule> connRules;  // per-connection limits (stage 4)
  std::string pingTarget = "1.1.1.1";
  // The speed test's endpoint. Cloudflare's by default, and changeable because
  // an address that is blocked or filtered here would leave the test unable to
  // run at all.
  std::string lineTestHost = "speed.cloudflare.com";
  // Which measurement the Speed Test page runs: 0 = the official Speedtest
  // service, 1 = the router's own test. Persisted, and it must round-trip.
  // The page opens on the dial. The official route (0) has no dial of its own -
  // it opens Ookla's page in the browser and takes the two numbers he reads off
  // it - so opening there meant the Speed Test page showed no gauge at all, which
  // is exactly what he reported twice. The dial is the page's own measurement (1).
  int lineTestMode = 1;
  // The result he read off the official test page and put in by hand. Kept
  // apart from the measurement FlowLock runs itself, so the page can say which
  // number came from where.
  float stOffDownMbps = 0.f;
  float stOffUpMbps = 0.f;
  long long stOffAt = 0;
  int pingThreshold = 15;                  // ms above baseline
  int bgLimitKB = 64;                      // limit for background apps when game mode slows instead of cutting
  // Save Mode: everything that can be limited is held to one low rate, except
  // the program the user is working in. The switch is never restored as on - it
  // starts off every launch - and the page says so.
  bool saverOn = false;
  int saverSlowKB = 64;                    // the rate everything else is held to
  int saverLevel = 1;                      // the exempt program: 0 High, 1 Normal, 2 Medium
  std::string saverApp;                    // empty means whatever is in front
  std::vector<std::string> saverKeep;      // apps he keeps at full speed
  // Which of the two modes the page is on: 0 Soft (the slow rate) and 1 Choke
  // (everything not exempt gets nothing). The mode is remembered; the switch
  // itself is not, so neither mode comes back on by itself.
  int saverMode = 0;
  std::vector<std::string> chokeKeep;      // Choke: programs that keep the internet
  // The Delivery Optimization value Save Mode found before it wrote its own, so
  // stopping puts back exactly what was there. Not empty means the value is
  // still ours: a launch that finds it puts it back before anything else runs.
  std::string doPrior;
  std::atomic<bool> dirty{false};

  bool load();  // false when the file could not be read or was not a JSON object
  void save();
  // The same parse and the same JSON, from and to text. The window asks the
  // service for its settings instead of reading its own copy, and sends a
  // change back the same way, so one file decides what both sides run.
  bool loadText(const std::string& text);
  std::string saveText();
};
