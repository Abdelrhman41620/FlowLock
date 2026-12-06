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
  games = {"valorant-win64-shipping.exe", "valorant.exe", "cs2.exe", "dota2.exe",
           "fortniteclient-win64-shipping.exe", "overwatch.exe", "r5apex.exe", "leagueoflegends.exe",
           "rocketleague.exe", "deadlock.exe", "marvel-win64-shipping.exe", "cod.exe", "modernwarfare.exe",
           "r6-siege.exe", "rainbowsix.exe", "pubg.exe", "tslgame.exe", "destiny2.exe", "rustclient.exe",
           "escapefromtarkov.exe", "genshinimpact.exe", "deltaforceclient-win64-shipping.exe",
           "thefinals.exe", "bf2042.exe", "bf6.exe", "fc25.exe", "eafc25.exe", "minecraft.windows.exe",
           "gta5.exe", "gtav.exe", "warframe.x64.exe", "apex_legends.exe"};
  allow = {"discord.exe", "discordcanary.exe", "discordptb.exe"};
  std::ifstream f(ConfigPath());
  if (!f) return;
  try {
    json j = json::parse(f, nullptr, true, true);
    theme = j.value("theme", theme);
    lang = j.value("lang", lang);
    gameMode = j.value("gameMode", gameMode);
    pingGuard = j.value("pingGuard", pingGuard);
    osd = j.value("osd", osd);
    showAll = j.value("showAll", showAll);
    autostart = j.value("autostart", autostart);
    noDriver = j.value("noDriver", noDriver);
    lightMode = j.value("lightMode", lightMode);
    vpnHttpsOnly = j.value("vpnHttpsOnly", vpnHttpsOnly);
    prioOn = j.value("prioOn", prioOn);
    lineDownKB = j.value("lineDownKB", lineDownKB);
    lineUpKB = j.value("lineUpKB", lineUpKB);
    autoDownKB = j.value("autoDownKB", autoDownKB);
    autoUpKB = j.value("autoUpKB", autoUpKB);
    if (j.contains("prio") && j["prio"].is_object()) {
      for (auto it = j["prio"].begin(); it != j["prio"].end(); ++it) {
        int v = it.value().is_number_integer() ? it.value().get<int>() : 2;
        if (v >= 0 && v <= 3 && v != 2) prio[Lower(it.key())] = v;
      }
    }
    pingTarget = j.value("pingTarget", pingTarget);
    pingThreshold = j.value("pingThreshold", pingThreshold);
    bgLimitKB = j.value("bgLimitKB", bgLimitKB);
    strictCut = j.value("strictCut", strictCut);
    overlay = j.value("overlay", overlay);
    if (j.contains("games") && j["games"].is_array()) {
      games.clear();
      for (auto& g : j["games"]) games.push_back(Lower(g.get<std::string>()));
    }
    if (j.contains("allow") && j["allow"].is_array()) {
      allow.clear();
      for (auto& g : j["allow"]) allow.push_back(Lower(g.get<std::string>()));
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
    j["showAll"] = showAll;
    j["autostart"] = autostart;
    j["noDriver"] = noDriver;
    j["lightMode"] = lightMode;
    j["vpnHttpsOnly"] = vpnHttpsOnly;
    j["prioOn"] = prioOn;
    j["lineDownKB"] = lineDownKB;
    j["lineUpKB"] = lineUpKB;
    j["autoDownKB"] = autoDownKB;
    j["autoUpKB"] = autoUpKB;
    {
      json pr = json::object();
      for (auto& kv : prio)
        if (kv.second != 2) pr[kv.first] = kv.second;
      j["prio"] = pr;
    }
    j["pingTarget"] = pingTarget;
    j["pingThreshold"] = pingThreshold;
    j["bgLimitKB"] = bgLimitKB;
    j["strictCut"] = strictCut;
    j["overlay"] = overlay;
    j["games"] = games;
    j["allow"] = allow;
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
