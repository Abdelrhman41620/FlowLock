#pragma once
#include <atomic>
#include <chrono>
#include <utility>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "core/sensors.h"
#include "config.h"
#include "core/pingguard.h"
#include "core/priority.h"
#include "core/quota.h"
#include "core/choke.h"
#include "core/connlimit.h"
#include "core/stats.h"

class LightRules;

struct ProcRow {
  std::string name;
  // The full image path, so the window can read the app's own icon from the
  // exe itself instead of guessing at it. Empty when the engine has not
  // identified the process yet.
  std::string path;
  int instances = 0;
  double downBps = 0, upBps = 0;
  uint64_t totalDown = 0, totalUp = 0;
  bool blocked = false;
  bool throttled = false;
  bool isGame = false;
  bool allowed = false;
  int level = 2;  // priority level 0..3
  // Save Mode: 0 nothing, 1 held back to the slow rate, 2 exempt (the program
  // in front or one on the keep list), 3 cannot be limited. The page lists the
  // rows from this rather than inferring them from a rate.
  int saver = 0;
  // Choke: 0 not in this mode, 1 getting through, 2 cut off. The page lists the
  // ones getting through by name, because a choke the owner cannot read is a
  // choke he cannot trust.
  int choke = 0;
};

// The speed test as the window draws it. Every field comes from a run that
// actually happened: `phase` says which, and the two numbers stay 0 until that
// run measured them. `failCode` says why a run produced nothing, so the screen
// can name the failure instead of leaving an older number standing.
struct LineTestInfo {
  int phase = 0;  // 0 never run, 1 download, 2 upload, 3 finished, 4 failed
  double downBps = 0, upBps = 0;
  double atUnix = 0;  // when the run that produced these numbers finished
  int failCode = 0;   // 1 = nothing came back from the endpoint
};

// True for Windows and security-product processes that must never be blocked
// and are hidden from the apps table by default. Name is a lowercase exe name.
bool IsEssentialName(const std::string& name);
// True for anti-cheat and platform-session processes a game cannot stay
// online without (Riot Vanguard, Riot Client, BattlEye, EasyAntiCheat).
// Game mode and panic mute never cut these. Name is a lowercase exe name.
bool IsGameCompanion(const std::string& name);

// Start tracing. A machine with no console cannot show why Engine::start
// dies partway, and a fast-fail leaves no exception to catch. The host
// installs a writer here and the start path reports each step, so the last
// line in the log names the last step that ran.
extern void (*g_engineStartTrace)(const char*);

class Engine {
 public:
  explicit Engine(Config& cfg);
  ~Engine();
  bool start(std::string& err);
  // Light mode: no driver. Firewall rules for blocks, QoS for upload limits.
  bool startLight(std::string& err);
  void stop();
  bool light() const { return light_; }
  int lightBlocked() const { return lightBlocked_; }
  int lightThrottled() const { return lightThrottle_; }
  std::string lightError();
  // Debug: the exe paths the light engine tried to block on its last apply.
  std::string lightWantList();

  std::vector<ProcRow> snapshot();
  // What the engine is holding, for the memory measurement: the sizes of the
  // containers that grow with use. No behaviour, no policy, just counts.
  struct MemStats {
    size_t procs = 0;       // processes tracked
    size_t flows = 0;       // flow map entries
    size_t fallback = 0;    // fallback pid map
    size_t pending = 0;     // processes waiting to be resolved
    size_t connBuckets = 0; // per-connection limiter buckets
    size_t pingSamples = 0; // ping history samples
    size_t remoteSlots = 0; // flow slots in use
    int activeSends = 0;    // packets inside the re-inject path right now
    bool intercept = false, sniff = false;
    int queueTimeMs = 0;  // the shaping queue time the driver actually applied
  };
  MemStats memStats();
  void setPanic(bool on) { panic_ = on; }
  bool panic() const { return panic_; }

  // Detection only. It never touches the network by itself: it is what makes the
  // on-screen button appear.
  std::string detectedGame() const;
  // True when the detected game owns the foreground window, not just a process
  // that happens to be running. Auto game mode keys off this.
  bool detectedForeground() const;
  // The process the detector took for the game, 0 when none is known. The overlay
  // uses it to follow the game's window rather than the game's process.
  uint32_t gamePid() const { return gamePid_.load(); }
  bool launcherRunning() const;

  // Game mode is entered by the user (the button or Ctrl+Alt+G), never on its own.
  bool engaged() const { return engaged_; }
  bool autoEngaged() const { return autoEngaged_; }
  std::string engagedGame() const;
  // The numbers the in-game overlay draws. They are read here, in the service,
  // so the overlay keeps working when the window is in the tray.
  sensors::Snapshot sensorsSnapshot() const;
  // autoMode: engaged by the smart detector, not by the user. It only ever slows
  // background apps (never a full cut), so a wrong guess cannot cost him the internet.
  void engage(const std::string& game, bool autoMode = false);
  void disengage();
  // One program's rule, set from the page: the same block flag the app's own
  // switch writes. Nothing else about the rule is touched. False when there was
  // nothing to set, so a caller can tell "done" from "did nothing".
  bool setAppRule(const std::string& exe, bool block);

  bool gameActive() const { return engaged_; }  // kept for older call sites
  bool pingGuardActive() const { return pingActive_; }
  double pingMs() const { return pingMs_; }
  double pingBaseline() const { return pingBase_; }
  // What the guard sees and what it decided: 0 watching, 1 slowing background
  // apps, 2 the line (nothing of ours is sending, so slowing cannot help).
  int pingState() const { return pingState_; }
  bool pingOnServer() const { return pingOnServer_.load(); }  // measuring the match server, not the set target
  double pingLossPct() const { return pingLoss_; }
  double pingJitterMs() const { return pingJitter_; }
  // Test hook (--ping-force): pin the guard's decision so a measurement can
  // compare the same traffic with and without the clamp.
  void forcePingGuard(bool on) { forceGuard_ = on; }
  std::vector<float> pingHistory();
  double totalDownBps() const { return totDown_; }
  double totalUpBps() const { return totUp_; }
  bool running() const { return running_; }

  // The settings this engine runs on. The web window changes the same config
  // the built-in window changes, so one file decides what both surfaces show,
  // and a switch on the page is the switch the engine obeys.
  Config& config() { return cfg_; }
  // Priorities. lineDownBps/lineUpBps: the capacity the scheduler works with
  // (typed in, else measured or learned; 0 = not known yet, nothing is slowed).
  double lineDownBps() const { return lineDown_; }
  double lineUpBps() const { return lineUp_; }
  bool prioClamping() const { return prioClamp_; }
  int prioLevelOf(const std::string& exe);
  // The result of an active measurement of the line, bytes/second.
  void setLineMeasured(double downBps, double upBps);
  // Starts a measurement now (the Measure button). False when one is already running.
  bool measureLineNow();
  bool measuringLine() const { return measuring_; }
  // Save Mode's Windows Update half: 0 not applied, 1 applied, 2 Windows would
  // not take it (managed machine or no rights). The page says which of the three.
  int saverDoState() const { return saverDoState_.load(); }
  uint32_t saverDoKB() const { return saverDoKB_.load(); }
  // The process that owns the window in front, for the page to name. Empty when
  // it could not be read, in which case the page says nothing is exempt.
  std::string saverInFront() const;
  // Choke: whether it is on, the names that are getting through right now, how
  // many are cut off, and how many flows had no owner we could name (those are
  // let through once their window is spent, and counted here rather than
  // hidden).
  bool chokeOn() const { return chokeOn_.load(); }
  std::vector<std::string> chokeExempt();
  int chokeCut();
  // The programs that are getting nothing right now, by name, so the page can
  // offer the one press that lets one back in instead of only counting them.
  std::vector<std::string> chokeCutNames();
  int chokeUnattributed() const { return (int)chokeGrace_.failedOpen(); }
  // The speed test's own state, and the endpoint it measures against.
  LineTestInfo lineTest() const;
  std::string lineTestHost();
  // Quotas: usage per quota, events to show the user, manual reset.
  std::vector<quota::Status> quotaStatus();
  std::vector<quota::Event> takeQuotaEvents();
  void resetQuota(const std::string& id);
  // Per-connection limits: how many connections are being tracked right now.
  size_t connTracked();
  // Long-term stats and the connection log (stage 6).
  std::vector<stats::Day> appHistory(const std::string& app);
  std::vector<std::string> historyApps();
  std::string exportHistoryCsv();
  std::vector<stats::Entry> recentConnections(size_t max);
  std::string connLogPath();
  size_t logLines_ = 0;      // lines already in today's connection log
  std::string logPath_;      // which day that count belongs to
  // The intercept handle is the only thing that can add latency: packets wait
  // for the app while it is open. It exists only while there is narrowing to
  // enforce. At idle the app keeps a passive tap instead, which copies packets
  // for the speed counters without the real packets ever waiting.
  bool interceptOn() const { return interceptOn_; }
  bool sniffOn() const { return sniffOn_; }
  int blockedApps();
  uint64_t blockedPackets();
  // Where the packets actually went: no owner at all, an owner that is the
  // machine's own stack, an owner that was policed, or one that was dropped.
  // These four settle why a blocked program keeps its traffic.
  struct PacketVerdicts {
    uint64_t noOwner = 0, systemStack = 0, policed = 0, dropped = 0;
  };
  PacketVerdicts packetVerdicts() const;
  int throttledApps();
  std::vector<std::string> blockedNames();

 private:
  struct Pkt {
    std::vector<char> data;
    unsigned char addr[96];  // WINDIVERT_ADDRESS storage
  };
  struct Limiter {
    double tokens = 0;
    std::chrono::steady_clock::time_point last{};
    std::deque<Pkt> q;
    size_t qbytes = 0;
  };
  struct Proc {
    uint32_t pid = 0;
    std::string name;
    std::string path;  // full exe path, for the firewall rules
    // name and path are written once, by resolveLoop, under procMu_. Readers on
    // the packet path cannot take a lock, so they check this flag (release on
    // write, acquire on read) before touching the strings: a half-written
    // std::string read there is a crash, not a cosmetic race.
    std::atomic<bool> named{false};
    std::atomic<uint64_t> up{0}, down{0};
    std::atomic<uint64_t> qUp{0}, qDown{0};  // billable bytes only (no LAN, no loopback)
    std::atomic<uint64_t> limUp{0}, limDown{0};  // bytes per second, 0 = unlimited
    std::atomic<bool> blocked{false};
    // Packets actually thrown away because of that verdict. It is the one
    // number that tells "the rule is set" apart from "the rule is enforced":
    // a blocked row with this at zero means the packets never reached the
    // verdict at all.
    std::atomic<uint64_t> dropped{0};
    bool throttled = false;
    int saver = 0;  // Save Mode verdict, see ProcRow::saver
    std::atomic<int> choke{0};  // 0 not choking, 1 through, 2 cut off
    bool isGame = false;
    bool allowed = false;
    int level = 2;                                   // priority level, set by controlLoop
    struct Budget {
      std::atomic<int64_t> room{-1};   // bytes left before a Block quota is reached, -1 = none
      std::atomic<uint64_t> spent{0};  // bytes seen since the last tick
    };
    Budget qb[3];                                    // 0 both directions, 1 down, 2 up
    std::atomic<bool> quotaBlock{false};             // a reached Block quota covers this process
    std::atomic<uint64_t> quotaThrottle{0};          // bytes/second from reached Throttle quotas, 0 = none
    std::atomic<uint64_t> prioDown{0}, prioUp{0};    // caps from the priority scheduler, 0 = none
    std::atomic<bool> neverNarrow{false};  // game/companion/essential/unknown/allowed: driver fast-path
    std::mutex qm;
    Limiter lim[2];  // 0 = down (inbound), 1 = up (outbound)
    bool pending = false;
    uint64_t prevUp = 0, prevDown = 0, prevQUp = 0, prevQDown = 0;
    double upBps = 0, downBps = 0;
    std::chrono::steady_clock::time_point lastActive{};
  };
  struct Policy {
    std::unordered_map<std::string, Rule> rules;
    std::unordered_set<std::string> games;
    std::unordered_set<std::string> allow;
    std::unordered_map<std::string, int> prio;
    std::vector<connlimit::Rule> conn;
    bool prioOn = false;
    bool gameMode = true, pingGuard = false, strictCut = true, engaged = false;
    std::string engagedGame;
    uint64_t bgBytes = 64 * 1024;
    std::string pingTarget;
    int threshold = 15;
    bool saverOn = false;
    uint64_t saverSlowBytes = 64 * 1024;
    int saverLevel = 1;
    std::string saverApp;   // an app he pinned as the exempt one; empty = in front
    std::string saverFg;    // the process that owns the window in front, this cycle
    std::unordered_set<std::string> saverKeep;
    int saverMode = 0;  // 0 Soft, 1 Choke
    std::unordered_set<std::string> chokeKeep;
    std::unordered_set<uint32_t> chokeVisiblePids;  // processes with a window on screen
    // Programs that had a window in the last ten minutes, by name. A chat client
    // that closes to the tray is still the program he is using.
    std::unordered_set<std::string> chokeRecentNames;
    // Programs that are never a game: the built-in list plus the ones he added.
    std::vector<std::string> gameExclude;
  };

  void netLoop();
  void sniffLoop();
  void resolveLoop();
  void winEventLoop();  // foreground-change hook: detection without polling
  void lightLoop();
  void flowLoop();
  void pumpLoop();
  void controlLoop();
  void pingLoop();
  void handlePacket(char* data, unsigned len, void* addr);
  void countPacket(char* data, unsigned len, void* addr);
  void sendPacket(const char* data, unsigned len, void* addr);
  void queueResolve(uint32_t pid);
  void ensureNetwork(bool want, const std::string& portsKey, const std::string& incF,
                     const std::string& excF);
  void swapSniff(const std::string& filter);        // tapMu_ held
  void openInterceptLocked(const std::string& filter);  // tapMu_ held
  std::shared_ptr<Proc> getProc(uint32_t pid);
  uint32_t lookupPid(uint8_t proto, uint16_t lport, uint16_t rport, uint32_t remote,
                     uint64_t remote6 = 0);
  void refreshFallback();
  void applyPolicy(Proc& p, const Policy& pol, bool pingActive);

  Config& cfg_;
  void* net_ = nullptr;     // intercept: open only while narrowing is enforced
  void* sniff_ = nullptr;   // passive tap: open whenever the intercept is not
  std::atomic<bool> interceptOn_{false};
  std::atomic<int> netQueueTimeMs_{0};
  std::atomic<bool> sniffOn_{false};
  // A handle that went away under a receive loop: the loop exits and the control
  // loop rebuilds it, instead of spinning a core forever on a dead handle.
  std::atomic<bool> netBroken_{false};
  std::atomic<bool> sniffBroken_{false};
  std::atomic<int> activeSends_{0};
  std::thread netThread_, sniffThread_;
  std::mutex tapMu_;
  std::mutex resMu_;
  std::condition_variable resCv_;
  std::deque<uint32_t> resolveQueue_;  // pids the resolver thread must identify
  std::atomic<bool> dirtyTick_{false};  // resolver finished: controlLoop wakes early
  std::string activePortsKey_;          // protected-ports set installed in the driver filters
  std::chrono::steady_clock::time_point lastFilterChange_{};
  std::chrono::steady_clock::time_point lastWantAt_{};
  std::chrono::steady_clock::time_point lastFlowSweep_{};
  bool light_ = false;
  std::thread lightThread_;
  std::unique_ptr<LightRules> lightRules_;
  std::atomic<int> lightBlocked_{0}, lightThrottle_{0};
  std::string lightErr_;
  std::string lightWant_;
  std::mutex lightErrMu_;
  void* flow_ = nullptr;
  std::atomic<bool> running_{false};
  std::atomic<bool> panic_{false};
  // The last time an unattributed packet forced a read of Windows' connection
  // table, in milliseconds. Bounded so a storm of unknown traffic cannot turn
  // the packet thread into a polling loop.
  std::atomic<long long> lastFbForceMs_{0};
  std::atomic<bool> engaged_{false};
  std::atomic<uint32_t> gamePid_{0};
  // Present streak for the generalised detector: which process was presenting
  // and for how many consecutive detection passes. Written and read only by the
  // control loop.
  uint32_t presentPid_ = 0;
  int presentStreak_ = 0;
  int etwFails_ = 0;       // control thread only
  int measureFails_ = 0;   // control thread only: how many line measurements came back empty
  mutable std::mutex snapMu_;
  sensors::Snapshot snap_;
  std::atomic<bool> autoEngaged_{false};
  std::atomic<bool> pingActive_{false};
  std::atomic<double> pingMs_{0}, pingBase_{0};
  std::atomic<double> pingLoss_{0}, pingJitter_{0};
  std::atomic<bool> pingOnServer_{false};
  std::atomic<int> pingState_{0};
  std::atomic<bool> forceGuard_{false};
  PingGuard guard_;
  std::atomic<double> totDown_{0}, totUp_{0};
  struct MachineBudget {
    std::atomic<int64_t> room{-1};
    std::atomic<uint64_t> spent{0};
  };
  MachineBudget mqb_[3];
  stats::History statsHist_;
  std::mutex statsMu_;
  std::string connLogBuf_;
  std::unordered_map<uint64_t, std::string> loggedFlows_;  // flow key -> "verdict|rule"
  // Where each connection goes, recorded from the packet path with no lock:
  // a fixed table of (key, address) slots written and read with atomics. A
  // collision just loses a log line's address, never a packet or a decision.
  static constexpr size_t kRemoteSlots = 4096;
  std::unique_ptr<std::atomic<uint64_t>[]> remoteKeys_{new std::atomic<uint64_t>[kRemoteSlots]};
  std::unique_ptr<std::atomic<uint32_t>[]> remoteAddrs_{new std::atomic<uint32_t>[kRemoteSlots]};
  std::chrono::steady_clock::time_point lastStatsFlush_{};
  int64_t lastStatsDay_ = 0;
  void updateStats(const std::vector<std::pair<std::string, std::pair<uint64_t, uint64_t>>>& deltas);
  void logDecisions(const std::vector<std::shared_ptr<Proc>>& list, const Policy& pol);
  void flushStats();
  connlimit::Buckets connBuckets_;
  std::mutex connMu_;
  std::chrono::steady_clock::time_point lastConnPrune_{};
  quota::Tracker quota_;
  std::mutex quotaMu_;
  std::vector<quota::Event> quotaEvents_;
  std::chrono::steady_clock::time_point lastQuotaSave_{};
  bool quotaLoaded_ = false;
  void updateQuotas(const std::vector<std::shared_ptr<Proc>>& list, const Policy& pol, bool pingActive,
                    double dtSec);
  void saveQuotaUsage();
  prio::Scheduler sched_;
  std::atomic<double> lineDown_{0}, lineUp_{0};        // the capacity in use
  std::atomic<double> learnedDown_{0}, learnedUp_{0};  // best seen or measured
  std::atomic<double> measuredDown_{0}, measuredUp_{0};  // last real measurement
  std::chrono::steady_clock::time_point lastLineDecay_{};
  std::atomic<bool> prioClamp_{false};
  std::atomic<bool> measuring_{false};
  // The speed test as the window sees it: written by the measure thread only.
  std::atomic<int> ltPhase_{0}, ltFail_{0};
  std::atomic<double> ltDown_{0}, ltUp_{0}, ltAt_{0};
  std::thread measureThread_;
  std::thread hookThread_;
  unsigned long hookTid_ = 0;  // the hook thread's id, so stop can post it WM_QUIT
  // The process list detection reads, refreshed when the window in front changes
  // or every five seconds, instead of a full snapshot on every control cycle.
  std::unordered_set<uint32_t> detAlive_;
  std::unordered_set<std::string> detRunning_;
  std::unordered_map<uint32_t, std::string> detPidName_;
  // Save Mode: what the Delivery Optimization value was set to, whether Windows
  // accepted it, and the foreground process the page names.
  void syncSaverDo(bool on, int slowKB);
  void restoreSaverDoOnStart();
  std::atomic<int> saverDoState_{0};
  std::atomic<uint32_t> saverDoKB_{0};
  bool doApplied_ = false;
  int doAppliedKB_ = 0;
  mutable std::mutex saverMu_;
  // Choke's one door: a flow with no owner is held for its window and then let
  // through once, never twice. The queue is bounded, and a full queue fails
  // open rather than dropping a packet nothing has judged.
  choke::Grace chokeGrace_{40, 4096};
  struct GracePkt {
    std::vector<char> data;
    unsigned char addr[96];
    uint64_t due = 0;
  };
  std::mutex graceMu_;
  std::deque<GracePkt> graceQ_;
  void drainGrace();

  std::atomic<bool> chokeOn_{false};
  std::atomic<uint64_t> pkNoOwner_{0}, pkSystem_{0}, pkPoliced_{0}, pkDropped_{0};
  // The scan's own state, so it belongs to the engine rather than to a static
  // inside the loop that fills it.
  std::unordered_set<uint32_t> visiblePids_;
  // When each program was last on screen. A program that closes to the tray -
  // Telegram does, and so do most chat and game clients - has no visible window
  // any more, and a choke that only allows what it can see takes that program's
  // network away while he is still using it. The window stays a door for a
  // while after it is gone.
  std::unordered_map<std::string, std::chrono::steady_clock::time_point> seenOnScreen_;
  std::chrono::steady_clock::time_point lastVisibleScan_{};
  mutable std::mutex chokeMu_;
  std::vector<std::string> chokeExempt_;
  std::vector<std::string> chokeCut_;
  std::string saverFg_;
  std::chrono::steady_clock::time_point lastSnap_{};
  std::string detGame_;   // the game exe the last snapshot listed, empty when none
  uint32_t lastFgSerial_ = 0;
  std::mutex measureMu_;  // the thread handle moves between the pipe and control threads
  std::chrono::steady_clock::time_point lastMeasure_{};
  std::atomic<bool> idleNow_{false};
  double avgDown_ = 0, avgUp_ = 0;                     // controlLoop only
  std::chrono::steady_clock::time_point lastSaveLine_{};
  void updatePriorities(const std::vector<std::shared_ptr<Proc>>& list, const Policy& pol, bool pingActive);
  uint32_t selfPid_ = 0;

  mutable std::mutex detMu_;
  std::string detected_;
  std::string engagedGame_;
  bool detFg_ = false;
  bool launcher_ = false;

  std::mutex procMu_;
  std::unordered_map<uint32_t, std::shared_ptr<Proc>> procs_;
  std::mutex flowMu_;
  // One entry per flow Windows told us about: who owns it, where it goes, and
  // when it was last confirmed. FLOW_DELETED can be missed (reopening the flow
  // handle drops the events in flight), so an entry is swept when it goes
  // quiet or when its process is gone - a reused local port must never keep
  // pointing at a dead process.
  struct FlowEntry {
    uint32_t pid = 0;
    uint32_t remote = 0;  // remote IPv4, 0 when unknown (IPv6 or no address)
    // An IPv6 flow is a different flow from any IPv4 one, and two of them on the
    // same ports are different flows too. Without this the entry could not tell
    // them apart, and a reused local port inherited whichever process was there
    // first - which is how a browser's download was charged to another program.
    uint64_t remote6 = 0;
    std::chrono::steady_clock::time_point seen{};
  };
  std::unordered_map<uint64_t, FlowEntry> flows_;
  std::mutex fbMu_;
  std::unordered_map<uint32_t, uint32_t> fallback_;
  std::mutex pendMu_;
  std::vector<std::shared_ptr<Proc>> pending_;
  std::mutex histMu_;
  // Stamped probes, pooled to 1Hz on read: the chart wants 180 one-second
  // samples, the guard wants every 500ms probe. Pooling on read serves both
  // without the plot changing shape when the probe cadence changes.
  std::deque<std::pair<double, float>> hist_;
  std::mutex polMu_;
  std::shared_ptr<const Policy> policy_;
  std::mutex nameMu_;
  std::unordered_map<std::string, bool> gameNames_;

  std::vector<std::thread> threads_;
};
