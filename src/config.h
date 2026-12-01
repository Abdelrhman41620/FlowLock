#pragma once
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

struct Rule {
  int downKB = 0;  // 0 = unlimited
  int upKB = 0;
  bool block = false;
};

struct Config {
  std::mutex m;
  std::map<std::string, Rule> rules;       // key: lowercase exe name
  std::vector<std::string> games;          // lowercase exe names
  int theme = 0;                           // see theme.h
  int lang = 0;                            // 0 = English, 1 = Arabic
  bool gameMode = true;
  bool pingGuard = false;
  bool osd = false;
  bool autostart = false;
  std::string pingTarget = "1.1.1.1";
  int pingThreshold = 15;                  // ms above baseline
  int bgLimitKB = 64;                      // limit for background apps in game mode / ping guard
  std::atomic<bool> dirty{false};

  void load();
  void save();
};
