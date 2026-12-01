#include "config.h"
#include "util.h"
#include <fstream>
#include <shlobj.h>
#include <filesystem>
#include <nlohmann/json.hpp>

using nlohmann::json;

static std::filesystem::path ConfigPath() {
  PWSTR p = nullptr;
  std::filesystem::path dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) {
    dir = std::filesystem::path(p) / L"FlowLock";
    CoTaskMemFree(p);
  } else {
    dir = L".";
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir / L"config.json";
}

void Config::load() {
  std::lock_guard<std::mutex> lk(m);
  games = {"valorant-win64-shipping.exe", "cs2.exe", "dota2.exe", "fortniteclient-win64-shipping.exe",
           "overwatch.exe", "r5apex.exe", "leagueoflegends.exe", "rocketleague.exe"};
  std::ifstream f(ConfigPath());
  if (!f) return;
  try {
    json j = json::parse(f, nullptr, true, true);
    theme = j.value("theme", theme);
    lang = j.value("lang", lang);
    gameMode = j.value("gameMode", gameMode);
    pingGuard = j.value("pingGuard", pingGuard);
    osd = j.value("osd", osd);
    autostart = j.value("autostart", autostart);
    pingTarget = j.value("pingTarget", pingTarget);
    pingThreshold = j.value("pingThreshold", pingThreshold);
    bgLimitKB = j.value("bgLimitKB", bgLimitKB);
    if (j.contains("games") && j["games"].is_array()) {
      games.clear();
      for (auto& g : j["games"]) games.push_back(Lower(g.get<std::string>()));
    }
    if (j.contains("rules") && j["rules"].is_object()) {
      for (auto it = j["rules"].begin(); it != j["rules"].end(); ++it) {
        Rule r;
        r.downKB = it.value().value("downKB", 0);
        r.upKB = it.value().value("upKB", 0);
        r.block = it.value().value("block", false);
        rules[Lower(it.key())] = r;
      }
    }
  } catch (...) {
    // keep defaults on a corrupt file
  }
}

void Config::save() {
  json j;
  {
    std::lock_guard<std::mutex> lk(m);
    j["theme"] = theme;
    j["lang"] = lang;
    j["gameMode"] = gameMode;
    j["pingGuard"] = pingGuard;
    j["osd"] = osd;
    j["autostart"] = autostart;
    j["pingTarget"] = pingTarget;
    j["pingThreshold"] = pingThreshold;
    j["bgLimitKB"] = bgLimitKB;
    j["games"] = games;
    json r = json::object();
    for (auto& kv : rules) {
      if (kv.second.downKB == 0 && kv.second.upKB == 0 && !kv.second.block) continue;
      r[kv.first] = {{"downKB", kv.second.downKB}, {"upKB", kv.second.upKB}, {"block", kv.second.block}};
    }
    j["rules"] = r;
  }
  std::ofstream f(ConfigPath(), std::ios::trunc);
  if (f) f << j.dump(2);
  dirty = false;
}
