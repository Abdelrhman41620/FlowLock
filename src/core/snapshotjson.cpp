#include "core/snapshotjson.h"

#include <chrono>
#include <ctime>

#include "backend.h"
#include "config.h"
#include "nlohmann/json.hpp"

using nlohmann::json;

namespace {

// The web UI's shape, field for field: ui-web/src/data/mockSnapshot.ts.
// If one of these names changes here it has to change there in the same commit.
json Snapshot(Backend& b) {
  const auto rows = b.snapshot();
  const int64_t nowMs =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count();
  static const auto started = std::chrono::steady_clock::now();
  const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::steady_clock::now() - started)
                          .count();

  json apps = json::array();
  for (const auto& r : rows) {
    apps.push_back(json{
        {"id", r.name},
        {"name", r.name},
        {"exe", r.name},
        {"downBps", r.downBps},
        {"upBps", r.upBps},
        {"totalDown", r.totalDown},
        {"totalUp", r.totalUp},
        {"blocked", r.blocked},
        {"throttled", r.throttled},
        {"level", r.level},
        {"isGame", r.isGame},
        {"allowed", r.allowed},
    });
  }

  // The engine keeps ping as a ring of values with no timestamps; the page wants
  // a time per sample, so one second apart counting back from now.
  json history = json::array();
  const auto pings = b.pingHistory();
  for (size_t i = 0; i < pings.size(); ++i) {
    const int64_t t = nowMs - (int64_t)(pings.size() - 1 - i) * 1000;
    history.push_back(json{{"t", t}, {"ms", pings[i]}, {"loss", 0.0}});
  }

  json exempt = json::array();
  for (const auto& name : b.chokeExempt()) exempt.push_back(name);

  // A finished run becomes the newest history entry; nothing is invented for a
  // run that has not happened.
  json runs = json::array();
  const auto line = b.lineTest();
  if (line.phase == 3 && line.atUnix > 0) {
    runs.push_back(json{{"id", "engine-" + std::to_string((int64_t)line.atUnix)},
                        {"at", (int64_t)(line.atUnix * 1000)},
                        {"target", "pc"},
                        {"pingMs", b.pingMs()},
                        {"downMbps", line.downBps * 8.0 / 1e6},
                        {"upMbps", line.upBps * 8.0 / 1e6},
                        {"server", "line test"}});
  }

  const bool light = b.light();
  return json{
      {"schema", 1},
      {"ts", nowMs},
      {"engine",
       // Running, and reachable when a service owns it: a pipe that is up over
       // an engine that is not running is not a connected engine, and the page
       // says "not started" rather than a green light over nothing.
       json{{"connected", b.running() && (!b.remote() || b.connected())},
            {"version", FLOWLOCK_VERSION},
            {"driver", light ? "Windows Firewall" : "WinDivert"},
            {"mode", light ? "light" : "full"},
            {"admin", true},
            {"uptimeSec", uptime}}},
      // The adapter facts are not on Backend yet; they are empty strings rather
      // than guesses, and the page shows a dash for an empty value.
      {"connection",
       json{{"adapter", ""},
            {"localIp", ""},
            {"gateway", ""},
            {"dns", ""},
            {"lineDownMbps", b.lineDownBps() * 8.0 / 1e6},
            {"lineUpMbps", b.lineUpBps() * 8.0 / 1e6}}},
      {"ping",
       json{{"ms", b.pingMs()},
            {"jitterMs", b.pingJitterMs()},
            {"lossPct", b.pingLossPct()},
            {"baselineMs", b.pingBaseline()},
            {"guardActive", b.pingGuardActive()},
            {"target", b.matchIp()},
            {"history", history}}},
      {"totals",
       json{{"downBps", b.totalDownBps()},
            {"upBps", b.totalUpBps()},
            {"sessionDown", 0},
            {"sessionUp", 0}}},
      {"apps", apps},
      {"game",
       json{{"active", b.engaged()},
            {"auto", b.autoEngaged()},
            {"detected", b.detectedGame().empty() ? json(nullptr) : json(b.detectedGame())},
            {"exempt", exempt},
            {"cutCount", b.chokeCut()}}},
      // The update feed is not read from here: the badge stays off until the
      // host passes the answer in, so nothing on screen claims an update exists.
      {"update", json{{"available", false}, {"version", nullptr}}},
      {"speedTest", json{{"history", runs}}},
  };
}

// Step one of the binding: the frame the page reads first. Only what the
// engine already reports - no derived figure, no placeholder.
json LiveFrame(Backend& b) {
  const int64_t nowMs =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count();
  static const auto started = std::chrono::steady_clock::now();
  const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::steady_clock::now() - started)
                          .count();

  json apps = json::array();
  for (const auto& r : b.snapshot()) {
    apps.push_back(json{
        {"name", r.name},
        // The exe's own path, so the host can read the app's real icon from the
        // file instead of guessing one. Empty when the engine has not
        // identified the process yet.
        {"path", r.path},
        {"downBps", r.downBps},
        {"upBps", r.upBps},
        {"level", r.level},
        {"blocked", r.blocked},
        {"throttled", r.throttled},
        {"isGame", r.isGame},
    });
  }

  json exempt = json::array();
  for (const auto& name : b.chokeExempt()) exempt.push_back(name);

  const bool light = b.light();
  return json{
      {"schema", 1},
      {"ts", nowMs},
      {"engine",
       // Running, and reachable when a service owns it. This frame is the one the
       // page reads, and it used to ask only the pipe: on a machine where this
       // process is the engine there is no pipe, so the page was told "offline"
       // over a running engine and disabled every control that drives it. The
       // page's own words for it were "Engine offline" while the rail beside it
       // printed the engine's version and driver from the same frame.
       json{{"connected", b.running() && (!b.remote() || b.connected())},
            {"version", FLOWLOCK_VERSION},
            {"driver", light ? "Windows Firewall" : "WinDivert"},
            {"mode", light ? "light" : "full"},
            {"uptimeSec", uptime}}},
      {"ping",
       json{{"ms", b.pingMs()},
            {"lossPct", b.pingLossPct()},
            {"jitterMs", b.pingJitterMs()},
            {"baselineMs", b.pingBaseline()},
            {"guardActive", b.pingGuardActive()}}},
      // The detected game and what Game Mode is holding back, all read from the
      // engine. An empty name is "no game", never a guess.
      {"game",
       json{{"detected", b.detectedGame().empty() ? json(nullptr) : json(b.detectedGame())},
            {"active", b.engaged()},
            {"auto", b.autoEngaged()},
            {"cutCount", b.chokeCut()},
            {"exempt", exempt}}},
      {"apps", apps},
      // The switches the page drives and the values behind them, read from the
      // config the engine enforces. Nothing on the page flips on its own.
      {"settings", SettingsJson(b)},
  };
}

}  // namespace

json SettingsJson(Backend& b) {
  // What the engine's tracker has counted, read before the config is locked so
  // nothing here holds a lock across another object's call.
  const auto counted = b.quotaStatus();

  Config cfg;
  b.settingsForFrame(cfg);

  json rules = json::object();
  json prio = json::object();
  json keep = json::array();
  json chokeKeep = json::array();
  json quotas = json::array();
  json out;
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    for (const auto& kv : cfg.rules) {
      rules[kv.first] = json{{"downKB", kv.second.downKB}, {"upKB", kv.second.upKB}};
    }
    for (const auto& kv : cfg.prio) prio[kv.first] = kv.second;
    for (const auto& k : cfg.saverKeep) keep.push_back(k);
    for (const auto& k : cfg.chokeKeep) chokeKeep.push_back(k);
    // The quota as it is defined, plus what the tracker has counted against it:
    // the page shows the same usage the app's own window shows.
    for (const auto& d : cfg.quotas) {
      uint64_t used = 0;
      bool reached = false;
      for (const auto& s : counted) {
        if (s.id == d.id) {
          used = s.used;
          reached = s.reached;
          break;
        }
      }
      quotas.push_back(json{{"id", d.id},
                            {"app", d.app},
                            {"limitBytes", d.limitBytes},
                            {"used", used},
                            {"reached", reached},
                            {"action", d.action},
                            {"period", d.period},
                            {"dir", d.dir},
                            {"resetDay", d.resetDay},
                            {"resetHour", d.resetHour},
                            {"enabled", d.enabled},
                            {"extraBytes", d.extraBytes},
                            {"throttleBps", d.throttleBps}});
    }
    out = json{
        {"saver",
         json{{"on", cfg.saverOn},
              {"mode", cfg.saverMode == 1 ? 1 : 0},
              {"slowKB", cfg.saverSlowKB},
              {"level", cfg.saverLevel},
              {"app", cfg.saverApp},
              {"keep", keep},
              {"chokeKeep", chokeKeep}}},
        {"guard", json{{"on", cfg.pingGuard}}},
        {"osd",
         json{{"on", cfg.osd},
              {"mask", cfg.osdMask},
              {"corner", cfg.osdCorner},
              {"theme", cfg.osdTheme},
              {"layout", cfg.osdLayout},
              {"inGame", cfg.osdInGame}}},
        {"prio", json{{"on", cfg.prioOn}, {"levels", prio}}},
        {"rules", rules},
        {"quotas", quotas},
    };
  }
  // Panic Mute is the engine's own state, not a saved setting: it is off again
  // after a restart, so it is read from the engine and never from the file.
  out["panic"] = b.panic();
  return out;
}

std::string BuildSnapshotJson(Backend& backend) { return Snapshot(backend).dump(); }

std::string BuildLiveFrameJson(Backend& backend) { return LiveFrame(backend).dump(); }
