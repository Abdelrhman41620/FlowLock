#include "backend.h"
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include "core/ipc.h"
#include "core/matchping.h"
#include "service.h"
#include "util.h"

using nlohmann::json;

namespace {
std::string TimestampText(int64_t ts) {
  struct tm tmv {};
  time_t tt = (time_t)ts;
  localtime_s(&tmv, &tt);
  char when[32];
  std::snprintf(when, sizeof when, "%04d-%02d-%02d %02d:%02d:%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
  return when;
}
}  // namespace

Backend::Backend(Engine* eng) : eng_(eng) {
  if (!eng_) poll_ = std::thread([this] { pollLoop(); });
}

Backend::~Backend() {
  stop_.store(true);
  if (poll_.joinable()) poll_.join();
}

std::string Backend::lastError() const {
  std::lock_guard<std::mutex> lk(errMu_);
  return err_;
}

double Backend::nowSec() const {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// One request over the pipe. The answer is the body the service sent; a broken
// pipe leaves `reply` empty and records why, so the window can say the service
// stopped instead of drawing stale numbers as if they were live.
bool Backend::call(const std::string& cmd, const std::string& args, std::string& reply) {
  if (!svc::ServiceRunning()) {
    connected_.store(false);
    std::lock_guard<std::mutex> lk(errMu_);
    err_ = "the FlowLock service is not running";
    return false;
  }
  // Built by the json library, not by gluing strings: an argument can carry a
  // quote or a backslash (an app name, a path), and glue turns that into a body
  // the service rejects - which reads to the user as the app freezing.
  json envelope{{"cmd", cmd}};
  json parsedArgs = json::parse(args, nullptr, false);
  envelope["args"] = parsedArgs.is_discarded() ? json::object() : parsedArgs;
  const std::string body = envelope.dump();
  std::wstring werr;
  reply.clear();
  if (!svc::Call(body, reply, werr)) {
    connected_.store(false);
    std::lock_guard<std::mutex> lk(errMu_);
    err_ = Narrow(werr);
    return false;
  }
  json r = json::parse(reply, nullptr, false);
  if (r.is_discarded() || !r.value("ok", false)) {
    std::lock_guard<std::mutex> lk(errMu_);
    err_ = r.is_discarded() ? "the service sent an answer that is not JSON"
                            : r.value("error", std::string("the service refused"));
    return false;
  }
  connected_.store(true);
  return true;
}

void Backend::pollLoop() {
  int tick = 0;
  while (!stop_.load()) {
    if (!svc::ServiceRunning()) {
      // Nothing to ask. Say so once and keep the thread quiet, so a window left
      // open after the service stopped neither spins nor stalls on the pipe.
      if (connected_.load()) {
        connected_.store(false);
        std::lock_guard<std::mutex> lk(errMu_);
        err_ = "the FlowLock service is not running";
      }
      for (int i = 0; i < 20 && !stop_.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    // The pipe is asked with no lock held: a service that stops answering must
    // never freeze the window's own reads behind it.
    std::string statusReply, snapReply;
    // Status every other pass: two and a half times a second is enough for the
    // gauges and half the pipe traffic.
    const bool gotStatus = tick % 2 == 0 && call(ipc::cmd::kStatus, "", statusReply);
    // The app list is what the window draws. With the window closed nobody reads
    // it, so it is asked for once a second instead of four times, and the pipe
    // carries status only. Nothing about the engine's work changes: it is the
    // service that shapes, counts and enforces, and this process only asks.
    const bool wantSnap = uiActive_.load() || (tick % 4 == 0);
    const bool gotSnap = wantSnap && call(ipc::cmd::kSnapshot, "", snapReply);
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (gotStatus) {
        json r = json::parse(statusReply, nullptr, false);
        if (!r.is_discarded() && r.contains("status")) applyStatus(r["status"].dump());
      }
      if (gotSnap) {
        json r = json::parse(snapReply, nullptr, false);
        if (!r.is_discarded() && r.contains("apps")) {
          std::vector<ProcRow> rows;
          for (const auto& a : r["apps"]) {
            ProcRow p;
            p.name = a.value("name", std::string());
            p.path = a.value("path", std::string());
            p.instances = a.value("instances", 1);
            p.downBps = a.value("downBps", 0.0);
            p.upBps = a.value("upBps", 0.0);
            p.level = a.value("level", 2);
            p.throttled = a.value("throttled", false);
            p.blocked = a.value("blocked", false);
            p.saver = a.value("saver", 0);
            rows.push_back(p);
          }
          rows_ = rows;
        }
      }
    }
    // The settings the page shows, on this thread and never on the window's:
    // once a second is enough for switches, and the window thread only ever
    // reads the answer this one left behind.
    if (tick % 4 == 1) {
      std::string cfgReply;
      if (call(ipc::cmd::kGetConfig, "", cfgReply)) {
        json r = json::parse(cfgReply, nullptr, false);
        if (!r.is_discarded() && r.contains("config") && r["config"].is_string()) {
          std::lock_guard<std::mutex> lk(setMu_);
          setText_ = r["config"].get<std::string>();
          setTextAt_ = nowSec();
        }
      }
    }
    tick++;
    for (int i = 0; i < 5 && !stop_.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}

void Backend::ShowUi() { uiActive_.store(true); }

void Backend::historyCacheSizes(size_t* apps, size_t* days, size_t* conns) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (apps) *apps = histApps_.size();
  if (days) *days = hist_.size();
  if (conns) *conns = conns_.size();
}

void Backend::HideUi() {
  uiActive_.store(false);
  // Give the History tables back: a day table, a connection log and an app list
  // that nothing is looking at. The refresh stamps go to -1 with them so the next
  // visit asks again rather than showing an empty table under a fresh timestamp.
  // The app snapshot, the live status and the quota events stay: the tray, the
  // OSD and the notifications still read those, and status.json is the service's.
  std::lock_guard<std::mutex> lk(mu_);
  hist_.clear();
  hist_.shrink_to_fit();
  histApps_.clear();
  histApps_.shrink_to_fit();
  conns_.clear();
  conns_.shrink_to_fit();
  histAppsAt_ = -1;
  histAppAt_ = -1;
  connsAt_ = -1;
}

void Backend::applyStatus(const std::string& text) {
  json j = json::parse(text, nullptr, false);
  if (j.is_discarded()) return;
  Remote r;
  r.down = j.value("downBps", 0.0);
  r.up = j.value("upBps", 0.0);
  r.lineDown = (double)j.value("lineDownKBs", (long long)0) * 1024.0;
  r.lineUp = (double)j.value("lineUpKBs", (long long)0) * 1024.0;
  r.lineTest.phase = j.value("ltPhase", 0);
  r.lineTest.downBps = j.value("ltDownBps", 0.0);
  r.lineTest.upBps = j.value("ltUpBps", 0.0);
  r.lineTest.atUnix = j.value("ltAt", 0.0);
  r.lineTest.failCode = j.value("ltFail", 0);
  r.saverDoState = j.value("saverDoState", 0);
  r.saverDoKB = (uint32_t)j.value("saverDoKB", 0);
  r.saverInFront = j.value("saverInFront", std::string());
  r.chokeOn = j.value("chokeOn", false);
  r.chokeCut = j.value("chokeCut", 0);
  r.chokeUnattributed = j.value("chokeUnattributed", 0);
  r.chokeCutNames.clear();
  if (j.contains("chokeCutNames") && j["chokeCutNames"].is_array()) {
    for (auto& v : j["chokeCutNames"]) r.chokeCutNames.push_back(v.get<std::string>());
  }
  r.chokeExempt.clear();
  if (j.contains("chokeExempt") && j["chokeExempt"].is_array()) {
    for (auto& v : j["chokeExempt"]) r.chokeExempt.push_back(v.get<std::string>());
  }
  r.prioClamping = j.value("prioClamping", false);
  r.panic = j.value("panic", false);
  r.engaged = j.value("gameMode", false);
  r.engagedGame = j.value("engagedGame", std::string());
  r.autoEngaged = j.value("autoEngaged", false);
  r.fps = j.value("fps", -1.0);
  r.cpuPct = j.value("cpuPct", -1.0);
  r.ramUsedMb = j.value("ramUsedMb", -1.0);
  r.gpuPct = j.value("gpuPct", -1.0);
  r.cpuTempC = j.value("cpuTempC", -1.0);
  r.pingGuard = j.value("pingGuardActive", false);
  r.intercept = j.value("interceptOn", false);
  r.sniff = j.value("sniffOn", false);
  r.queueTimeMs = j.value("memQueueTimeMs", 0);
  r.lightOn = j.value("lightMode", false);
  r.running = j.value("running", false);
  r.detectedForeground = j.value("detectedForeground", false);
  r.launcher = j.value("launcher", false);
  r.detectedGame = j.value("detectedGame", std::string());
  r.gamePid = (uint32_t)j.value("gamePid", 0);
  r.lightError = j.value("lightError", std::string());
  r.lightWant = j.value("lightWant", std::string());
  r.pingMs = j.value("pingMs", 0.0);
  r.matchRtt = j.value("matchRtt", -1.0);
  r.matchPps = j.value("matchPps", 0);
  r.matchState = j.value("matchState", std::string("none"));
  r.matchIp = j.value("matchIp", std::string());
  r.pingBase = j.value("pingNormalMs", 0.0);
  r.pingLoss = j.value("pingLossPct", 0.0);
  r.pingJitter = j.value("pingJitterMs", 0.0);
  r.pingState = j.value("pingGuardState", 0);
  if (j.contains("pingHistory") && j["pingHistory"].is_array())
    for (const auto& v : j["pingHistory"])
      if (v.is_number()) r.pingHist.push_back(v.get<float>());
  r.blocked = j.value("blockedApps", 0);
  r.throttled = j.value("throttledApps", 0);
  r.lightBlocked = j.value("lightBlocked", 0);
  r.lightThrottled = j.value("lightThrottled", 0);
  if (j.contains("blockedNames") && j["blockedNames"].is_array())
    for (const auto& v : j["blockedNames"]) r.blockedNames.push_back(v.get<std::string>());
  r.connTracked = (size_t)j.value("connTracked", (long long)0);
  if (j.contains("quotas") && j["quotas"].is_array()) {
    for (const auto& q : j["quotas"]) {
      quota::Status s;
      s.id = q.value("id", std::string());
      s.app = q.value("app", std::string());
      s.used = (uint64_t)q.value("usedBytes", (long long)(q.value("usedMB", (long long)0) * 1024ll * 1024ll));
      s.limit = (uint64_t)q.value("limitBytes", (long long)(q.value("limitMB", (long long)0) * 1024ll * 1024ll));
      s.reached = q.value("reached", false);
      s.action = q.value("action", 0);
      r.quotas.push_back(s);
    }
  }
  r_ = r;
}

// ------------------------------------------------------------------ settings
void Backend::loadConfig(Config& cfg) {
  if (eng_) {
    cfg.load();
    return;
  }
  std::string reply;
  if (!call(ipc::cmd::kGetConfig, "", reply)) return;
  json r = json::parse(reply, nullptr, false);
  if (r.is_discarded() || !r.contains("config")) return;
  cfg.loadText(r["config"].get<std::string>());
}

void Backend::saveConfig(Config& cfg) {
  if (eng_) {
    cfg.save();
    forgetSettings();
    return;
  }
  const std::string text = cfg.saveText();
  json args = {{"config", text}};
  std::string reply;
  if (!call(ipc::cmd::kSetConfig, args.dump(), reply)) {
    // The settings are still only in memory and the window keeps saying so: a
    // silent failure here is a user watching his own changes disappear.
    cfg.dirty = true;
    return;
  }
  // The service wrote its copy; the window keeps the same settings in memory so
  // the next save does not send an older version back over it.
  cfg.loadText(text);
  cfg.dirty = false;
  forgetSettings();
  // The write went through the service, so the copy the page reads is taken
  // again here, on this thread: a read-back that showed the value from before
  // the write would tell the page its switch did not save.
  refreshSettingsNow();
}

void Backend::refreshSettingsNow() {
  std::string reply;
  if (!call(ipc::cmd::kGetConfig, "", reply)) return;
  json r = json::parse(reply, nullptr, false);
  if (r.is_discarded() || !r.contains("config") || !r["config"].is_string()) return;
  std::lock_guard<std::mutex> lk(setMu_);
  setText_ = r["config"].get<std::string>();
  setTextAt_ = nowSec();
}

void Backend::forgetSettings() {
  std::lock_guard<std::mutex> lk(setMu_);
  setTextAt_ = -1;
}

bool Backend::editConfig(const std::function<void(Config&)>& fn) {
  if (eng_) {
    // Local: the app's own config, the object the engine reads every tick, and
    // the one the app saves when it sees it dirty. Nothing is copied here, so a
    // switch the page flips is the switch the engine obeys on its next tick.
    Config& cfg = eng_->config();
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      fn(cfg);
      cfg.dirty = true;
    }
    forgetSettings();
    return true;
  }
  // The service owns the config: read it, change the one field, write it back
  // through the same call the settings page uses.
  Config cfg;
  loadConfig(cfg);
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    fn(cfg);
    cfg.dirty = true;
  }
  saveConfig(cfg);
  // True only when the write really landed: saveConfig leaves the flag set when
  // the service did not answer, and the caller reads the value back anyway.
  return !cfg.dirty;
}

void Backend::settingsForFrame(Config& out) {
  // loadText applies the file's rule that Save Mode never comes back on by
  // itself, which is right for a file and wrong for a switch the page is
  // looking at. saveText carries the live value, so it is taken from the text
  // after the parse, and the page shows the switch the engine actually has.
  auto apply = [&](const std::string& text) {
    out.loadText(text);
    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_discarded() && j.contains("saverOn") && j["saverOn"].is_boolean()) {
      out.saverOn = j["saverOn"].get<bool>();
    }
  };
  if (eng_) {
    // saveText takes the config's own lock, so it is called on its own and the
    // copy is parsed from the text: two locks on one mutex would be a hang.
    const std::string text = eng_->config().saveText();
    apply(text);
    return;
  }
  // Remote: the poll thread is the only thing that asks the service for the
  // settings, and this reads what it last brought back. This function runs on
  // the window thread once a frame; asking the pipe here meant the window
  // waited for the service's answer every second, and a service busy with real
  // traffic turned that into a window that did not paint. Nothing about what is
  // shown changes: it is the same text, one second older at worst.
  std::lock_guard<std::mutex> lk(setMu_);
  if (!setText_.empty()) apply(setText_);
}

// --------------------------------------------------------------- live numbers
std::vector<ProcRow> Backend::snapshot() {
  if (eng_) return eng_->snapshot();
  std::lock_guard<std::mutex> lk(mu_);
  return rows_;
}
double Backend::totalDownBps() const {
  if (eng_) return eng_->totalDownBps();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.down;
}
double Backend::totalUpBps() const {
  if (eng_) return eng_->totalUpBps();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.up;
}
double Backend::lineDownBps() const {
  if (eng_) return eng_->lineDownBps();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lineDown;
}
double Backend::lineUpBps() const {
  if (eng_) return eng_->lineUpBps();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lineUp;
}
bool Backend::prioClamping() const {
  if (eng_) return eng_->prioClamping();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.prioClamping;
}
int Backend::saverDoState() const {
  if (eng_) return eng_->saverDoState();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.saverDoState;
}
uint32_t Backend::saverDoKB() const {
  if (eng_) return eng_->saverDoKB();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.saverDoKB;
}
bool Backend::chokeOn() const {
  if (eng_) return eng_->chokeOn();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.chokeOn;
}

std::vector<std::string> Backend::chokeCutNames() const {
  if (eng_) return eng_->chokeCutNames();
  return r_.chokeCutNames;
}

std::vector<std::string> Backend::chokeExempt() const {
  if (eng_) return eng_->chokeExempt();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.chokeExempt;
}

int Backend::chokeCut() const {
  if (eng_) return eng_->chokeCut();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.chokeCut;
}

int Backend::chokeUnattributed() const {
  if (eng_) return eng_->chokeUnattributed();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.chokeUnattributed;
}

std::string Backend::saverInFront() const {
  if (eng_) return eng_->saverInFront();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.saverInFront;
}

bool Backend::measureLineNow() {
  if (eng_) return eng_->measureLineNow();
  // No lock across the pipe: the answer is not cached, so nothing needs one.
  std::string reply;
  if (!call(ipc::cmd::kLineMeasure, "", reply)) return false;
  json r = json::parse(reply, nullptr, false);
  return !r.is_discarded() && r.value("started", false);
}
bool Backend::measuringLine() const {
  if (eng_) return eng_->measuringLine();
  return false;
}
LineTestInfo Backend::lineTest() const {
  if (eng_) return eng_->lineTest();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lineTest;
}
bool Backend::running() const {
  if (eng_) return eng_->running();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.running;
}
bool Backend::panic() const {
  if (eng_) return eng_->panic();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.panic;
}
void Backend::setPanic(bool on) {
  if (eng_) {
    eng_->setPanic(on);
    return;
  }
  json args = {{"on", on}};
  std::string reply;
  if (!call(ipc::cmd::kPanic, args.dump(), reply)) return;
  std::lock_guard<std::mutex> lk(mu_);
  r_.panic = on;
}
bool Backend::engaged() const {
  if (eng_) return eng_->engaged();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.engaged;
}
double Backend::osdFps() const {
  if (eng_) return eng_->sensorsSnapshot().fps;
  return r_.fps;
}

uint32_t Backend::osdGamePid() const {
  if (eng_) return eng_->gamePid();
  return r_.gamePid;
}

double Backend::osdCpuPct() const {
  if (eng_) return eng_->sensorsSnapshot().cpuPct;
  return r_.cpuPct;
}

double Backend::osdRamUsedMb() const {
  if (eng_) return eng_->sensorsSnapshot().ramUsedMb;
  return r_.ramUsedMb;
}

double Backend::osdGpuPct() const {
  if (eng_) return eng_->sensorsSnapshot().gpuPct;
  return r_.gpuPct;
}

double Backend::osdCpuTempC() const {
  if (eng_) return eng_->sensorsSnapshot().cpuTempC;
  return r_.cpuTempC;
}

bool Backend::autoEngaged() const {
  if (eng_) return eng_->autoEngaged();
  return r_.autoEngaged;
}

std::string Backend::engagedGame() const {
  if (eng_) return eng_->engagedGame();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.engagedGame;
}
std::string Backend::detectedGame() const {
  if (eng_) return eng_->detectedGame();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.detectedGame;
}
bool Backend::detectedForeground() const {
  if (eng_) return eng_->detectedForeground();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.detectedForeground;
}
bool Backend::launcherRunning() const {
  if (eng_) return eng_->launcherRunning();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.launcher;
}
void Backend::engage(const std::string& game, bool autoMode) {
  if (eng_) {
    eng_->engage(game, autoMode);
    return;
  }
  json args = {{"game", game}, {"auto", autoMode}};
  std::string reply;
  if (!call(ipc::cmd::kGameEngage, args.dump(), reply)) return;
  std::lock_guard<std::mutex> lk(mu_);
  r_.engaged = true;
  r_.engagedGame = game;
}
bool Backend::setAppRule(const std::string& exe, bool block) {
  if (exe.empty()) return false;
  if (eng_) return eng_->setAppRule(exe, block);
  // The service owns the config: read it, set the one flag, write it back
  // through the same call the settings page uses.
  Config cfg;
  loadConfig(cfg);
  {
    std::lock_guard<std::mutex> lk(cfg.m);
    cfg.rules[exe].block = block;
    cfg.dirty = true;
  }
  saveConfig(cfg);
  // The answer is what came back, not what was sent: the service can refuse the
  // write, and a rule that did not save must not show as saved.
  Config back;
  loadConfig(back);
  std::lock_guard<std::mutex> lk(back.m);
  const auto it = back.rules.find(exe);
  return it != back.rules.end() && it->second.block == block;
}

void Backend::disengage() {
  if (eng_) {
    eng_->disengage();
    return;
  }
  std::string reply;
  if (!call(ipc::cmd::kGameDisengage, "", reply)) return;
  std::lock_guard<std::mutex> lk(mu_);
  r_.engaged = false;
  r_.engagedGame.clear();
}
bool Backend::pingGuardActive() const {
  if (eng_) return eng_->pingGuardActive();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingGuard;
}
double Backend::matchRtt() const {
  if (eng_) return matchping::Rtt();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.matchRtt;
}
std::string Backend::matchState() const {
  if (eng_) return matchping::State();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.matchState;
}
std::string Backend::matchIp() const {
  if (eng_) {
    const uint32_t ip = matchping::Endpoint();
    char b[32];
    snprintf(b, sizeof b, "%u.%u.%u.%u", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
    return ip ? std::string(b) : std::string();
  }
  std::lock_guard<std::mutex> lk(mu_);
  return r_.matchIp;
}

double Backend::pingMs() const {
  if (eng_) return eng_->pingMs();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingMs;
}
double Backend::pingBaseline() const {
  if (eng_) return eng_->pingBaseline();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingBase;
}
int Backend::pingState() const {
  if (eng_) return eng_->pingState();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingState;
}
double Backend::pingLossPct() const {
  if (eng_) return eng_->pingLossPct();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingLoss;
}
double Backend::pingJitterMs() const {
  if (eng_) return eng_->pingJitterMs();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingJitter;
}
std::vector<float> Backend::pingHistory() {
  if (eng_) return eng_->pingHistory();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.pingHist;
}
bool Backend::interceptOn() const {
  if (eng_) return eng_->interceptOn();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.intercept;
}
bool Backend::sniffOn() const {
  if (eng_) return eng_->sniffOn();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.sniff;
}
int Backend::queueTimeMs() const {
  if (eng_) return eng_->memStats().queueTimeMs;
  std::lock_guard<std::mutex> lk(mu_);
  return r_.queueTimeMs;
}
uint64_t Backend::blockedPackets() {
  if (eng_) return eng_->blockedPackets();
  return 0;
}

Engine::PacketVerdicts Backend::packetVerdicts() const {
  if (eng_) return eng_->packetVerdicts();
  return Engine::PacketVerdicts{};
}

int Backend::blockedApps() const {
  if (eng_) return eng_->blockedApps();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.blocked;
}
int Backend::throttledApps() const {
  if (eng_) return eng_->throttledApps();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.throttled;
}
std::vector<std::string> Backend::blockedNames() {
  if (eng_) return eng_->blockedNames();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.blockedNames;
}
bool Backend::light() const {
  if (eng_) return eng_->light();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lightOn;
}
int Backend::lightBlocked() const {
  if (eng_) return eng_->lightBlocked();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lightBlocked;
}
int Backend::lightThrottled() const {
  if (eng_) return eng_->lightThrottled();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lightThrottled;
}
std::string Backend::lightError() {
  if (eng_) return eng_->lightError();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lightError;
}
std::string Backend::lightWantList() {
  if (eng_) return eng_->lightWantList();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.lightWant;
}
size_t Backend::connTracked() const {
  if (eng_) return eng_->connTracked();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.connTracked;
}

// -------------------------------------------------------------------- quotas
std::vector<quota::Status> Backend::quotaStatus() {
  if (eng_) return eng_->quotaStatus();
  std::lock_guard<std::mutex> lk(mu_);
  return r_.quotas;
}

std::vector<quota::Event> Backend::takeQuotaEvents() {
  if (eng_) return eng_->takeQuotaEvents();
  bool stale = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    const double now = nowSec();
    // The window asks every frame; the service is asked twice a second at most,
    // and what comes back waits here until it has been shown.
    if (eventsAt_ < 0 || now - eventsAt_ > 0.5) {
      eventsAt_ = now;
      stale = true;
    }
  }
  if (stale) {
    std::string reply;
    if (call(ipc::cmd::kEvents, "", reply)) {
      json r = json::parse(reply, nullptr, false);
      if (!r.is_discarded() && r.contains("events")) {
        for (const auto& e : r["events"]) {
          quota::Event ev;
          ev.id = e.value("id", std::string());
          ev.app = e.value("app", std::string());
          ev.kind = e.value("warn", false) ? quota::EventKind::Warn : quota::EventKind::Reached;
          ev.pct = e.value("pct", 0);
          ev.used = (uint64_t)e.value("usedMB", (long long)0) * 1024ull * 1024ull;
          ev.limit = (uint64_t)e.value("limitMB", (long long)0) * 1024ull * 1024ull;
          ev.action = e.value("action", 0);
          std::lock_guard<std::mutex> lk(mu_);
          events_.push_back(ev);
        }
      }
    }
  }
  std::lock_guard<std::mutex> lk(mu_);
  std::vector<quota::Event> out;
  out.swap(events_);
  return out;
}

void Backend::resetQuota(const std::string& id) {
  if (eng_) {
    eng_->resetQuota(id);
    return;
  }
  json args = {{"id", id}};
  std::string reply;
  call(ipc::cmd::kQuotaReset, args.dump(), reply);
}

// ------------------------------------------------------------------- history
std::vector<std::string> Backend::historyApps() {
  if (eng_) return eng_->historyApps();
  bool stale = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    const double now = nowSec();
    if (histAppsAt_ < 0 || now - histAppsAt_ > 5.0) {
      histAppsAt_ = now;
      stale = true;
    }
  }
  if (stale) {
    std::string reply;
    if (call(ipc::cmd::kHistory, "{\"app\":\"\"}", reply)) {
      json r = json::parse(reply, nullptr, false);
      if (!r.is_discarded() && r.contains("apps")) {
        std::vector<std::string> apps;
        for (const auto& a : r["apps"]) apps.push_back(a.get<std::string>());
        std::lock_guard<std::mutex> lk(mu_);
        histApps_ = apps;
      }
    }
  }
  std::lock_guard<std::mutex> lk(mu_);
  return histApps_;
}

std::vector<stats::Day> Backend::appHistory(const std::string& app) {
  if (eng_) return eng_->appHistory(app);
  bool stale = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    const double now = nowSec();
    if (histApp_ != app || histAppAt_ < 0 || now - histAppAt_ > 2.0) {
      histApp_ = app;
      histAppAt_ = now;
      stale = true;
    }
  }
  if (stale) {
    json args = {{"app", app}};
    std::string reply;
    if (call(ipc::cmd::kHistory, args.dump(), reply)) {
      json r = json::parse(reply, nullptr, false);
      if (!r.is_discarded() && r.contains("days")) {
        std::vector<stats::Day> days;
        for (const auto& d : r["days"]) {
          stats::Day day;
          day.day = d.value("day", (long long)0);
          day.down = (uint64_t)d.value("down", (long long)0);
          day.up = (uint64_t)d.value("up", (long long)0);
          days.push_back(day);
        }
        {
          std::lock_guard<std::mutex> lk(mu_);
          hist_ = days;
        }
      }
    }
  }
  { std::lock_guard<std::mutex> lk(mu_); return hist_; }
}

std::vector<stats::Entry> Backend::recentConnections(size_t max) {
  if (eng_) return eng_->recentConnections(max);
  bool stale = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    const double now = nowSec();
    if (connsAt_ < 0 || now - connsAt_ > 2.0) {
      connsAt_ = now;
      stale = true;
    }
  }
  if (stale) {
    json args = {{"max", (long long)max}};
    std::string reply;
    if (call(ipc::cmd::kConnections, args.dump(), reply)) {
      json r = json::parse(reply, nullptr, false);
      if (!r.is_discarded() && r.contains("connections")) {
        std::vector<stats::Entry> rows;
        for (const auto& e : r["connections"]) {
          stats::Entry en;
          en.ts = e.value("ts", (long long)0);
          en.app = e.value("app", std::string());
          en.remote = e.value("remote", std::string());
          en.remotePort = (uint16_t)e.value("remotePort", 0);
          en.proto = (uint8_t)e.value("proto", 0);
          en.rule = e.value("rule", std::string());
          const std::string v = e.value("verdict", std::string("Allowed"));
          if (v == "Blocked") en.verdict = stats::Verdict::Blocked;
          else if (v == "Limited") en.verdict = stats::Verdict::Limited;
          else if (v == "QuotaBlocked") en.verdict = stats::Verdict::QuotaBlocked;
          else if (v == "GameMode") en.verdict = stats::Verdict::GameMode;
          else if (v == "Panic") en.verdict = stats::Verdict::Panic;
          else en.verdict = stats::Verdict::Allowed;
          rows.push_back(en);
        }
        {
          std::lock_guard<std::mutex> lk(mu_);
          conns_ = rows;
        }
      }
    }
  }
  std::lock_guard<std::mutex> lk(mu_);
  std::vector<stats::Entry> out(conns_);
  if (out.size() > max) out.resize(max);
  return out;
}

bool Backend::exportTo(const std::string& dir, std::string& err) {
  if (!eng_) {
    json args = {{"dir", dir}};
    std::string reply;
    if (!call(ipc::cmd::kExport, args.dump(), reply)) {
      err = lastError();
      return false;
    }
    return true;
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  {
    std::ofstream out(std::filesystem::path(dir) / "flowlock-history.csv", std::ios::trunc);
    if (!out) {
      err = "cannot write to " + dir;
      return false;
    }
    out << eng_->exportHistoryCsv();
  }
  std::ofstream out(std::filesystem::path(dir) / "flowlock-connections.csv", std::ios::trunc);
  if (!out) {
    err = "cannot write to " + dir;
    return false;
  }
  out << "\xEF\xBB\xBF" << "time,app,remote,remote_port,protocol,verdict,rule\n";
  for (const auto& e : eng_->recentConnections(20000))
    out << TimestampText(e.ts) << "," << stats::CsvCell(e.app) << "," << stats::CsvCell(e.remote) << ","
        << e.remotePort << "," << (e.proto == 6 ? "tcp" : e.proto == 17 ? "udp" : "other") << ","
        << stats::VerdictName(e.verdict) << "," << stats::CsvCell(e.rule) << "\n";
  return true;
}
