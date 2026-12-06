#pragma once
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#define FLOWLOCK_VERSION "1.4.2"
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

struct Config {
  std::mutex m;
  std::map<std::string, Rule> rules;       // key: lowercase exe name
  std::vector<std::string> games;          // lowercase exe names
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
  bool pingGuard = false;
  bool osd = false;
  bool showAll = false;                    // apps table: also list Windows/security processes
  bool autostart = false;
  bool noDriver = false;                   // start without the WinDivert driver (Connection Doctor only)
  bool lightMode = false;                  // no driver: Windows Firewall blocks + QoS upload limits
  bool vpnHttpsOnly = false;               // VPN list: only fetch over HTTPS, never a plain-HTTP mirror
  std::string pingTarget = "1.1.1.1";
  int pingThreshold = 15;                  // ms above baseline
  int bgLimitKB = 64;                      // limit for background apps when game mode slows instead of cutting
  std::atomic<bool> dirty{false};

  void load();
  void save();
};
