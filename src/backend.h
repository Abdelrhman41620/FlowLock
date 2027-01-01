#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "config.h"
#include "core/engine.h"
#include "core/quota.h"
#include "core/stats.h"

// One object the window draws from, whichever side owns the engine.
//
// Two shapes behind one name:
//   - local: the window started its own engine, and every answer is that
//     engine's, with nothing copied in between;
//   - remote: the service owns the engine, and every answer is the last thing
//     the service said over the pipe, refreshed on a poll thread.
// The window calls the same names either way, so no drawing code has to know
// which one it is talking to.
class Backend {
 public:
  // nullptr means the service owns the engine.
  explicit Backend(Engine* eng);
  ~Backend();
  Backend(const Backend&) = delete;
  Backend& operator=(const Backend&) = delete;

  bool remote() const { return eng_ == nullptr; }
  // Remote only: the pipe dropped, so what is on screen is the last thing the
  // service sent. The window says so rather than drawing it as current.
  bool connected() const { return connected_.load(); }
  std::string lastError() const;

  // Settings. Local: this machine's file. Remote: the service's file, through
  // config.set, so one file decides what both sides run.
  void loadConfig(Config& cfg);
  void saveConfig(Config& cfg);

  // Live numbers.
  std::vector<ProcRow> snapshot();
  double totalDownBps() const;
  double totalUpBps() const;
  double lineDownBps() const;
  double lineUpBps() const;
  bool prioClamping() const;
  bool measureLineNow();
  bool measuringLine() const;
  LineTestInfo lineTest() const;
  // Save Mode's Windows Update half as the service reports it: 0 not applied,
  // 1 applied, 2 Windows would not take it. And the process in front, so the
  // page can name what is exempt instead of assuming.
  int saverDoState() const;
  uint32_t saverDoKB() const;
  std::string saverInFront() const;
  // Choke: whether it is on, who is getting through by name, how many are cut
  // off, and how many flows had no owner to name.
  bool chokeOn() const;
  std::vector<std::string> chokeExempt() const;
  std::vector<std::string> chokeCutNames() const;
  int chokeCut() const;
  int chokeUnattributed() const;
  bool running() const;
  bool panic() const;
  void setPanic(bool on);
  bool engaged() const;
  std::string engagedGame() const;
  std::string detectedGame() const;
  bool detectedForeground() const;
  bool launcherRunning() const;
  void engage(const std::string& game, bool autoMode = false);
  // True when game mode was turned on by the detector, not by a press: that mode
  // only ever slows other apps, it never cuts them off.
  bool autoEngaged() const;
  // The overlay's numbers, whether they come from the engine in this process or
  // from the service that owns it.
  double osdFps() const;
  // The process the detector took for the game, 0 when unknown. The overlay only
  // draws while that process owns the window in front.
  uint32_t osdGamePid() const;
  double osdCpuPct() const;
  double osdRamUsedMb() const;
  double osdGpuPct() const;
  double osdCpuTempC() const;
  void disengage();
  // The page's Block/Unblock: one program's block flag, set where the app's own
  // switch sets it. The frame is the read-back, not this call.
  // True only when the flag is really set: the service's answer is read back
  // rather than assumed, so a block that did not save never shows as saved.
  bool setAppRule(const std::string& exe, bool block);

  // Settings the page may change, changed where the app's own window changes
  // them: on the config the engine enforces, through the same save. `fn` gets
  // that config under its lock and only sets fields. True when the write is
  // stored, which for the service means it answered and took it; the caller
  // answers with the value read back, never with the one it asked for.
  bool editConfig(const std::function<void(Config&)>& fn);
  // The settings the page shows, read from that same config. A frame reads
  // this, so in remote mode the text is kept for a second rather than asking
  // the service every second for a value the page itself is what changes.
  void settingsForFrame(Config& out);
  // Remote only: take the service's config text again right now, on the calling
  // thread. Used after a write so the read-back is the value that was written.
  void refreshSettingsNow();
  bool pingGuardActive() const;
  double pingMs() const;
  // The match server the game is on: its address, the wire to it, and what the
  // strip should say. "match" answered, "gateway" only the hop before it did,
  // "silent" nothing did, "none" no flow looks like a match.
  double matchRtt() const;
  std::string matchState() const;
  std::string matchIp() const;
  double pingBaseline() const;
  int pingState() const;
  double pingLossPct() const;
  double pingJitterMs() const;
  std::vector<float> pingHistory();
  bool interceptOn() const;
  bool sniffOn() const;
  int queueTimeMs() const;  // the shaping queue time the driver actually applied, 0 when shut
  int blockedApps() const;
  uint64_t blockedPackets();
  Engine::PacketVerdicts packetVerdicts() const;
  int throttledApps() const;
  std::vector<std::string> blockedNames();
  bool light() const;
  int lightBlocked() const;
  int lightThrottled() const;
  std::string lightError();
  std::string lightWantList();
  size_t connTracked() const;

  // Limits, quotas, history.
  std::vector<quota::Status> quotaStatus();
  std::vector<quota::Event> takeQuotaEvents();
  void resetQuota(const std::string& id);
  std::vector<stats::Day> appHistory(const std::string& app);
  std::vector<std::string> historyApps();
  std::vector<stats::Entry> recentConnections(size_t max);
  // Both CSVs into `dir`. When the service owns the data it writes the files
  // itself, because the window cannot read them.
  bool exportTo(const std::string& dir, std::string& err);
  // The window opening and closing. While it is closed nothing reads the app
  // list, the History tables or the connection log, so the client stops asking
  // for them and gives back what it kept. Status keeps being asked for at the
  // same rate: the tray tooltip and the OSD read it, and the service's own
  // enforcement never depends on this process at all.
  void ShowUi();
  void HideUi();
  // Test hook: how many rows each History cache holds, so the release can be
  // proven rather than assumed.
  void historyCacheSizes(size_t* apps, size_t* days, size_t* conns) const;

 private:
  struct Remote {
    double down = 0, up = 0, lineDown = 0, lineUp = 0;
    LineTestInfo lineTest;
    bool prioClamping = false, panic = false, engaged = false, pingGuard = false;
    bool intercept = false, sniff = false, lightOn = false, running = false;
    int queueTimeMs = 0;
    bool detectedForeground = false, launcher = false, autoEngaged = false;
    double fps = -1, cpuPct = -1, ramUsedMb = -1, gpuPct = -1, cpuTempC = -1;
    std::string engagedGame, detectedGame, lightError, lightWant;
    uint32_t gamePid = 0;
    double pingMs = 0, pingBase = 0, pingLoss = 0, pingJitter = 0;
    double matchRtt = -1;
    int matchPps = 0;
    std::string matchState = "none", matchIp;
    int pingState = 0;
    std::vector<float> pingHist;
    int blocked = 0, throttled = 0, lightBlocked = 0, lightThrottled = 0;
    std::vector<std::string> blockedNames;
    size_t connTracked = 0;
    int saverDoState = 0;
    uint32_t saverDoKB = 0;
    std::string saverInFront;
    bool chokeOn = false;
    std::vector<std::string> chokeExempt;
    std::vector<std::string> chokeCutNames;
    int chokeCut = 0;
    int chokeUnattributed = 0;
    std::vector<quota::Status> quotas;
  };

  void pollLoop();
  bool call(const std::string& cmd, const std::string& args, std::string& reply);
  void applyStatus(const std::string& reply);
  double nowSec() const;
  // A change landed: the next frame reads the settings again instead of the
  // copy kept from before it.
  void forgetSettings();

  Engine* eng_ = nullptr;
  // One lock for the pipe and for the cache behind it: the service answers one
  // client at a time, so two calls in flight would only queue anyway.
  mutable std::mutex mu_;
  Remote r_;
  std::vector<ProcRow> rows_;
  std::vector<stats::Day> hist_;
  std::string histApp_;
  std::vector<std::string> histApps_;
  double histAppsAt_ = -1;  // one timer each: a shared one starved the app list
  double histAppAt_ = -1;
  std::vector<stats::Entry> conns_;
  double connsAt_ = -1;
  std::vector<quota::Event> events_;
  double eventsAt_ = -1;
  std::atomic<bool> uiActive_{false};
  std::atomic<bool> connected_{false};
  std::atomic<bool> stop_{false};
  mutable std::mutex errMu_;
  std::string err_;
  std::mutex setMu_;
  std::string setText_;
  double setTextAt_ = -1;
  std::thread poll_;
};
