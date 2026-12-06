#pragma once
#include <cstdint>
#include <unordered_map>
#include <vector>

// Priorities: four levels, and a rule that is easy to say. An app is slowed only
// while a more important app is actually sending, and only enough to leave the
// line a little room, so the important app never waits behind a queue the
// others built.
//
// This file is pure arithmetic with no Windows calls in it, so CI can feed it
// synthetic traffic (--prio-selftest) and prove what it decides.
namespace prio {

enum Level { Critical = 0, High = 1, Normal = 2, Low = 3 };
constexpr int kLevels = 4;

// One app's recent behaviour, as the engine measured it. Rates are bytes/second.
struct App {
  uint32_t id = 0;       // the engine's key (the process id)
  int level = Normal;
  bool eligible = true;  // false: never slowed
  bool alwaysActive = false;  // the game itself: active while it runs, however quiet (system, anti-cheat, unidentified, the game itself)
  double down = 0, up = 0;
  double idleSec = 1e9;  // seconds since it last moved a byte
};

struct Caps {
  uint64_t down = 0, up = 0;  // bytes/second, 0 = not slowed
};

class Scheduler {
 public:
  // The share of the line left unused while a clamp is on. The unused part is
  // what keeps the queue empty: it is the whole reason slowing helps ping.
  static constexpr double kHeadroom = 0.15;
  // A level becomes active at kEnterBps on two updates in a row, and stops being
  // active only after it has stayed under kExitBps for kExitSec. The gap between
  // the two numbers is what keeps the clamp from flickering on a bursty game.
  static constexpr double kEnterBps = 24.0 * 1024.0;
  static constexpr double kExitBps = 8.0 * 1024.0;
  static constexpr double kExitSec = 2.0;
  // Caps move gently: a fall may take at most 30% off per update, a rise gives
  // back a quarter of the gap plus 5% of the line, and changes under 5% are ignored.
  static constexpr double kMaxFall = 0.70;
  static constexpr double kRiseShare = 0.25;
  static constexpr double kRiseLine = 0.05;

  // lineDown/lineUp: the line's capacity in bytes/second, 0 when unknown (then
  // nothing is slowed: with no capacity there is no honest budget).
  // nowSec: monotonic seconds. Returns the cap for each app that must be slowed.
  std::unordered_map<uint32_t, Caps> update(double nowSec, double lineDown, double lineUp,
                                            const std::vector<App>& apps);

  // Whether a more important level than `level` was active in the last update.
  bool clampOn(int dir) const { return clamp_[dir]; }  // 0 down, 1 up
  void reset();

 private:
  bool active_[2][kLevels] = {};
  unsigned char hist_[2][kLevels] = {};
  double belowSince_[2][kLevels] = {};
  std::unordered_map<uint32_t, Caps> last_;
  bool clamp_[2] = {false, false};
};

// What a level is allowed at least, as a share of the line: a slowed app is
// never starved to nothing.
double FloorShare(int level);

}  // namespace prio
