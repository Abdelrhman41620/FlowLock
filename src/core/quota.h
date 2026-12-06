#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Data quotas: "this app (or the whole machine) may move N MB a day, week or
// month", an action when it runs out, and an automatic reset on a schedule.
//
// No Windows calls in this file. The engine feeds it byte counts and the local
// time, and asks what is currently over its limit, so CI can drive it with a
// fake clock (--quota-selftest) and prove the resets and the actions.
namespace quota {

enum Dir { Both = 0, DownOnly = 1, UpOnly = 2 };
enum Period { Daily = 0, Weekly = 1, Monthly = 2 };
enum Action { Notify = 0, Throttle = 1, Block = 2 };

struct Def {
  std::string id;            // stable name, used to keep usage between runs
  std::string app;           // lowercase exe name, or "*" for the whole machine
  uint64_t limitBytes = 0;
  int dir = Both;
  int period = Monthly;
  int resetDay = 1;          // monthly: 1..28. weekly: 0 = Sunday .. 6 = Saturday. daily: ignored
  int resetHour = 0;         // 0..23, local time
  int action = Notify;
  uint64_t throttleBps = 0;  // for Throttle, bytes/second
  // A top-up bought mid-period (an extra pack on an Egyptian bundle). It raises
  // the limit for the current period only, and clears when the period rolls.
  uint64_t extraBytes = 0;
  bool enabled = true;
};

// Local wall-clock time, as the caller read it from Windows.
struct LocalTime {
  int year = 1970, month = 1, day = 1;  // month 1..12
  int hour = 0, minute = 0;
};

// Identifies the quota period a moment belongs to. Two moments have the same id
// exactly when no reset happened between them.
int64_t PeriodId(const LocalTime& t, int period, int resetDay, int resetHour);

// Warnings at 75, 90 and 98 percent: on a 140 GB bundle the last few gigabytes
// are the ones worth knowing about, and one warning at 80% misses them.
enum class EventKind { Warn, Reached };
struct Event {
  std::string id, app;
  EventKind kind;
  int pct = 0;  // for Warn: 75, 90 or 98
  uint64_t used = 0, limit = 0;
  int action = Notify;
};

struct Status {
  std::string id, app;
  uint64_t used = 0, limit = 0;
  bool reached = false;
  int action = Notify;
};

class Tracker {
 public:
  void configure(const std::vector<Def>& defs);
  // Bytes one app moved since the last call. The machine-wide quota is fed from
  // addMachine so a process the app list hides still counts.
  void add(const std::string& app, uint64_t down, uint64_t up);
  void addMachine(uint64_t down, uint64_t up);
  // Rolls periods over (a reset zeroes the usage) and returns the events that
  // happened since the last tick: each level fires once per period.
  std::vector<Event> tick(const LocalTime& now);

  bool anyReached() const;
  // Is `app` blocked by a reached Block quota (its own, or the machine's)?
  bool blocked(const std::string& app) const;
  // The tightest Throttle cap on `app` from reached quotas, 0 = none.
  uint64_t throttleBps(const std::string& app) const;
  bool machineBlocked() const;
  // Bytes `app` (or "*" for the machine) may still move before a Block quota of
  // direction `dir` is reached; -1 when no such quota is running. The engine
  // enforces this on the packet path so a fast line cannot overshoot the limit
  // between two ticks.
  int64_t blockRoom(const std::string& app, int dir) const;
  std::vector<Status> status() const;
  // Manual reset of one quota (the UI's Reset button).
  void reset(const std::string& id);

  // Usage survives a restart: one line per quota.
  std::string save() const;
  void load(const std::string& text);

 private:
  struct State {
    int64_t period = -1;
    uint64_t used = 0;
    uint64_t extra = 0;   // top-up applied to this period
    bool extraApplied = false;
    int warnedPct = 0;    // highest warning already raised
    bool reached = false;
  };
  std::vector<Def> defs_;
  std::map<std::string, State> st_;
  struct Pending { uint64_t down = 0, up = 0; };
  std::map<std::string, Pending> pend_;  // by app, "*" = machine
  std::map<std::string, uint64_t> usedExtra_;  // a top-up applies once, in the period it was bought
};

}  // namespace quota
