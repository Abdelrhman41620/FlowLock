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
  bool eligible = true;  // false: never slowed (system, anti-cheat, unidentified, the game itself)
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
  static constexpr double kHeadroom = 0.08;
  // Below this an app counts as quiet and does not make others wait.
  static constexpr double kActiveBps = 16.0 * 1024.0;
  // How long a level stays "active" after its last busy moment, so a game that
  // sends in bursts does not make the clamp flicker.
  static constexpr double kHoldSec = 3.0;

  // lineDown/lineUp: the line's capacity in bytes/second, 0 when unknown (then
  // nothing is slowed: with no capacity there is no honest budget).
  // nowSec: monotonic seconds. Returns the cap for each app that must be slowed.
  std::unordered_map<uint32_t, Caps> update(double nowSec, double lineDown, double lineUp,
                                            const std::vector<App>& apps);

  // Whether a more important level than `level` was active in the last update.
  bool clampOn(int dir) const { return clamp_[dir]; }  // 0 down, 1 up
  void reset();

 private:
  double lastBusy_[2][kLevels] = {{-1e9, -1e9, -1e9, -1e9}, {-1e9, -1e9, -1e9, -1e9}};
  std::unordered_map<uint32_t, Caps> last_;
  bool clamp_[2] = {false, false};
};

// What a level is allowed at least, as a share of the line: a slowed app is
// never starved to nothing.
double FloorShare(int level);

}  // namespace prio
