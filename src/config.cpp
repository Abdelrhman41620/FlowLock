#include "config.h"
#include "util.h"
#include <algorithm>
#include <fstream>
#include <shlobj.h>
#include <filesystem>
#include <nlohmann/json.hpp>

using nlohmann::json;

static std::atomic<bool> g_machineStorage{false};

void UseMachineStorage(bool on) { g_machineStorage.store(on); }

static std::filesystem::path ConfigPath() {
  PWSTR p = nullptr;
  std::filesystem::path dir;
  const KNOWNFOLDERID folder = g_machineStorage.load() ? FOLDERID_ProgramData : FOLDERID_RoamingAppData;
  if (SUCCEEDED(SHGetKnownFolderPath(folder, 0, nullptr, &p))) {
    dir = std::filesystem::path(p) / L"FlowLock";
    CoTaskMemFree(p);
  } else {
    dir = L".";
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir / L"config.json";
}

std::filesystem::path FlowLockDataDir() { return ConfigPath().parent_path(); }

bool Config::load() {
  std::string text;
  {
    std::ifstream f(ConfigPath());
    if (!f) return false;
    text.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  }
  return loadText(text);
}

bool Config::loadText(const std::string& text) {
  std::lock_guard<std::mutex> lk(m);
  games = {"valorant-win64-shipping.exe", "valorant.exe", "cs2.exe", "dota2.exe",
           "fortniteclient-win64-shipping.exe", "overwatch.exe", "r5apex.exe", "leagueoflegends.exe",
           "rocketleague.exe", "deadlock.exe", "marvel-win64-shipping.exe", "cod.exe", "modernwarfare.exe",
           "r6-siege.exe", "rainbowsix.exe", "pubg.exe", "tslgame.exe", "destiny2.exe", "rustclient.exe",
           "escapefromtarkov.exe", "genshinimpact.exe", "deltaforceclient-win64-shipping.exe",
           "thefinals.exe", "bf2042.exe", "bf6.exe", "fc25.exe", "eafc25.exe", "minecraft.windows.exe",
           "gta5.exe", "gtav.exe", "warframe.x64.exe", "apex_legends.exe"};
  allow = {"discord.exe", "discordcanary.exe", "discordptb.exe"};
  try {
    json j = json::parse(text, nullptr, true, true);
    theme = j.value("theme", theme);
    lang = j.value("lang", lang);
    gameMode = j.value("gameMode", gameMode);
    pingGuard = j.value("pingGuard", pingGuard);
    osd = j.value("osd", osd);
    autoGameMode = j.value("autoGameMode", autoGameMode);
    osdInGame = j.value("osdInGame", osdInGame);
    osdLayout = j.value("osdLayout", osdLayout);
    osdCorner = j.value("osdCorner", osdCorner);
    osdMask = j.value("osdMask", osdMask);
    osdTheme = j.value("osdTheme", osdTheme);
    showAll = j.value("showAll", showAll);
    autostart = j.value("autostart", autostart);
    noDriver = j.value("noDriver", noDriver);
    lightMode = j.value("lightMode", lightMode);
    vpnMode = j.value("vpnMode", vpnMode);
    // Nothing to migrate: the old key was never written to disk (the switch only
    // lived for the session), and the plain-HTTP mirrors are off unless asked for.
    vpnAllowHttpMirrors = j.value("vpnAllowHttpMirrors", vpnAllowHttpMirrors);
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
    if (j.contains("quotas") && j["quotas"].is_array()) {
      quotas.clear();
      for (auto& q : j["quotas"]) {
        quota::Def d;
        d.id = q.value("id", std::string());
        d.app = Lower(q.value("app", std::string("*")));
        if (d.id.empty()) continue;
        d.limitBytes = (uint64_t)std::max<long long>(0, q.value("limitMB", 0LL)) * 1024ull * 1024ull;
        d.dir = std::clamp(q.value("dir", 0), 0, 2);
        d.period = std::clamp(q.value("period", 2), 0, 2);
        d.resetDay = q.value("resetDay", 1);
        d.resetHour = std::clamp(q.value("resetHour", 0), 0, 23);
        d.action = std::clamp(q.value("action", 0), 0, 2);
        // A new quota throttles at the floor the shaper holds. The stored value
        // is kept exactly as written - the round-trip test is right to insist on
        // that - and the floor is applied where the number is handed to the
        // shaper, in quota.cpp.
        d.throttleBps = (uint64_t)std::max(1, q.value("throttleKB", 200)) * 1024ull;
        d.enabled = q.value("enabled", true);
        d.extraBytes = (uint64_t)std::max<long long>(0, q.value("extraMB", 0LL)) * 1024ull * 1024ull;
        quotas.push_back(d);
      }
    }
    if (j.contains("connRules") && j["connRules"].is_array()) {
      connRules.clear();
      for (auto& c : j["connRules"]) {
        connlimit::Rule r;
        r.app = Lower(c.value("app", std::string()));
        {
          uint32_t a = 0;
          uint8_t bits = 0;
          if (connlimit::ParseCidr(c.value("remote", std::string()), a, bits)) {
            r.remoteV4 = a;
            r.prefixBits = bits;
          }
        }
        r.remotePort = (uint16_t)std::clamp(c.value("port", 0), 0, 65535);
        r.localPort = (uint16_t)std::clamp(c.value("localPort", 0), 0, 65535);
        r.proto = (uint8_t)std::clamp(c.value("proto", 0), 0, 17);
        r.downBps = (uint64_t)std::max(0, c.value("downKB", 0)) * 1024ull;
        r.upBps = (uint64_t)std::max(0, c.value("upKB", 0)) * 1024ull;
        r.block = c.value("block", false);
        r.enabled = c.value("enabled", true);
        connRules.push_back(r);
      }
    }
    pingTarget = j.value("pingTarget", pingTarget);
    lineTestHost = j.value("lineTestHost", lineTestHost);
    lineTestMode = j.value("lineTestMode", lineTestMode);
    stOffDownMbps = j.value("stOffDownMbps", stOffDownMbps);
    stOffUpMbps = j.value("stOffUpMbps", stOffUpMbps);
    stOffAt = j.value("stOffAt", stOffAt);
    pingThreshold = j.value("pingThreshold", pingThreshold);
    bgLimitKB = j.value("bgLimitKB", bgLimitKB);
    saverSlowKB = j.value("saverSlowKB", saverSlowKB);
    saverLevel = j.value("saverLevel", saverLevel);
    saverApp = j.value("saverApp", saverApp);
    saverKeep = j.value("saverKeep", saverKeep);
    saverMode = j.value("saverMode", saverMode) == 1 ? 1 : 0;
    chokeKeep = j.value("chokeKeep", chokeKeep);
    doPrior = j.value("doPrior", doPrior);
    // Save Mode never comes back on by itself: a limiter that outlives the
    // window it was switched on from is the thing that cannot be forgiven.
    saverOn = false;
    strictCut = j.value("strictCut", strictCut);
    overlay = j.value("overlay", overlay);
    webUi = j.value("webUi", webUi);
    if (j.contains("games") && j["games"].is_array()) {
      games.clear();
      for (auto& g : j["games"]) games.push_back(Lower(g.get<std::string>()));
    }
    if (j.contains("gameExclude") && j["gameExclude"].is_array()) {
      gameExclude.clear();
      for (auto& g : j["gameExclude"]) gameExclude.push_back(Lower(g.get<std::string>()));
    }
    if (j.contains("allow") && j["allow"].is_array()) {
      allow.clear();
      for (auto& g : j["allow"]) allow.push_back(Lower(g.get<std::string>()));
    }
    if (j.contains("rules") && j["rules"].is_object()) {
      // Cleared first, like allow, quotas and connRules: a rule deleted from the
      // file has to leave memory too, or a reload would keep enforcing it.
      rules.clear();
      for (auto it = j["rules"].begin(); it != j["rules"].end(); ++it) {
        Rule r;
        r.downKB = it.value().value("downKB", 0);
        r.upKB = it.value().value("upKB", 0);
        r.block = it.value().value("block", false);
        rules[Lower(it.key())] = r;
      }
    }
    return true;
  } catch (...) {
    // Keep the defaults on a corrupt file, and say so: a caller that was told
    // the reload worked while the old state stayed would be lying to the user.
    return false;
  }
}

std::string Config::saveText() {
  json j;
  {
    std::lock_guard<std::mutex> lk(m);
    j["theme"] = theme;
    j["lang"] = lang;
    j["gameMode"] = gameMode;
    j["pingGuard"] = pingGuard;
    j["osd"] = osd;
    j["autoGameMode"] = autoGameMode;
    j["osdInGame"] = osdInGame;
    j["osdLayout"] = osdLayout;
    j["osdCorner"] = osdCorner;
    j["osdMask"] = osdMask;
    j["osdTheme"] = osdTheme;
    j["showAll"] = showAll;
    j["autostart"] = autostart;
    j["noDriver"] = noDriver;
    j["lightMode"] = lightMode;
    j["vpnMode"] = vpnMode;
    j["vpnAllowHttpMirrors"] = vpnAllowHttpMirrors;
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
    {
      json qa = json::array();
      for (auto& d : quotas)
        qa.push_back({{"id", d.id}, {"app", d.app}, {"limitMB", (long long)(d.limitBytes / (1024ull * 1024ull))},
                      {"dir", d.dir}, {"period", d.period}, {"resetDay", d.resetDay}, {"resetHour", d.resetHour},
                      {"action", d.action}, {"throttleKB", (int)(d.throttleBps / 1024ull)}, {"enabled", d.enabled},
                      {"extraMB", (long long)(d.extraBytes / (1024ull * 1024ull))}});
      j["quotas"] = qa;
    }
    {
      json ca = json::array();
      for (auto& r : connRules)
        ca.push_back({{"app", r.app},
                      {"remote", r.prefixBits == 0 ? std::string() : connlimit::ToText(r.remoteV4) + "/" + std::to_string((int)r.prefixBits)},
                      {"port", r.remotePort}, {"localPort", r.localPort},
                      {"proto", r.proto}, {"downKB", (int)(r.downBps / 1024ull)}, {"upKB", (int)(r.upBps / 1024ull)},
                      {"block", r.block}, {"enabled", r.enabled}});
      j["connRules"] = ca;
    }
    j["pingTarget"] = pingTarget;
    j["lineTestHost"] = lineTestHost;
    j["lineTestMode"] = lineTestMode;
    j["stOffDownMbps"] = stOffDownMbps;
    j["stOffUpMbps"] = stOffUpMbps;
    j["stOffAt"] = stOffAt;
    j["pingThreshold"] = pingThreshold;
    j["bgLimitKB"] = bgLimitKB;
    j["saverOn"] = saverOn;
    j["saverSlowKB"] = saverSlowKB;
    j["saverLevel"] = saverLevel;
    j["saverApp"] = saverApp;
    j["saverKeep"] = saverKeep;
    j["saverMode"] = saverMode;
    j["chokeKeep"] = chokeKeep;
    j["doPrior"] = doPrior;
    j["strictCut"] = strictCut;
    j["overlay"] = overlay;
    j["webUi"] = webUi;
    j["games"] = games;
    j["gameExclude"] = gameExclude;
    j["allow"] = allow;
    json r = json::object();
    for (auto& kv : rules) {
      if (kv.second.downKB == 0 && kv.second.upKB == 0 && !kv.second.block) continue;
      r[kv.first] = {{"downKB", kv.second.downKB}, {"upKB", kv.second.upKB}, {"block", kv.second.block}};
    }
    j["rules"] = r;
  }
  return j.dump(2);
}

void Config::save() {
  const std::string text = saveText();
  // Written beside the file and swapped in, so a crash or a power cut in the
  // middle of a write leaves the settings he had instead of a truncated file
  // that reads back as defaults.
  const std::filesystem::path target = ConfigPath();
  const std::filesystem::path tmp = target.wstring() + L".tmp";
  bool wrote = false;
  {
    std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
    if (f) {
      f << text;
      f.flush();
      wrote = f.good();
    }
  }
  if (wrote && MoveFileExW(tmp.wstring().c_str(), target.wstring().c_str(),
                          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    dirty = false;
    return;
  }
  // The swap could not be made: write in place rather than lose the change, and
  // leave the temporary behind for nobody.
  std::ofstream f(target, std::ios::trunc);
  if (f) {
    f << text;
    dirty = false;
  }
  DeleteFileW(tmp.wstring().c_str());
}
