#include "core/priority.h"

#include <algorithm>

namespace prio {

double FloorShare(int level) {
  switch (level) {
    case High: return 0.20;
    case Normal: return 0.08;
    case Low: return 0.03;
    default: return 0.0;
  }
}

void Scheduler::reset() {
  for (auto& d : lastBusy_)
    for (double& t : d) t = -1e9;
  last_.clear();
  clamp_[0] = clamp_[1] = false;
}

std::unordered_map<uint32_t, Caps> Scheduler::update(double now, double lineDown, double lineUp,
                                                     const std::vector<App>& apps) {
  std::unordered_map<uint32_t, Caps> out;
  const double line[2] = {lineDown, lineUp};
  for (int dir = 0; dir < 2; dir++) {
    clamp_[dir] = false;
    const double L = line[dir];
    if (L <= 0) continue;

    // What each level is really moving. An app that is being slowed moves no
    // more than its cap, even if it asks for more, so its cap is what counts.
    double moving[kLevels] = {0, 0, 0, 0};
    int busyApps[kLevels] = {0, 0, 0, 0};
    for (const App& a : apps) {
      double rate = dir == 0 ? a.down : a.up;
      auto it = last_.find(a.id);
      if (it != last_.end()) {
        uint64_t cap = dir == 0 ? it->second.down : it->second.up;
        if (cap > 0) rate = std::min(rate, (double)cap);
      }
      if (rate > kActiveBps) {
        moving[a.level] += rate;
        busyApps[a.level]++;
        lastBusy_[dir][a.level] = now;
      }
    }
    bool active[kLevels];
    for (int l = 0; l < kLevels; l++) active[l] = (now - lastBusy_[dir][l]) <= kHoldSec;

    for (const App& a : apps) {
      if (!a.eligible || a.level <= Critical) continue;
      bool higher = false;
      double higherMoving = 0;
      for (int l = 0; l < a.level; l++) {
        if (active[l]) higher = true;
        higherMoving += moving[l];
      }
      if (!higher) continue;
      // Only an app that has a recent pulse is slowed: a long-quiet one is left
      // alone, and its first packets are caught by the next update.
      double rate = dir == 0 ? a.down : a.up;
      if (rate <= 1024.0 && a.idleSec > 5.0) continue;
      clamp_[dir] = true;
      double budget = L * (1.0 - kHeadroom) - higherMoving;
      double floorBps = std::max(L * FloorShare(a.level), 24.0 * 1024.0);
      int n = std::max(1, busyApps[a.level] + (rate > kActiveBps ? 0 : 1));
      double cap = std::max(floorBps, budget / n);
      cap = std::min(cap, L);
      Caps& c = out[a.id];
      (dir == 0 ? c.down : c.up) = (uint64_t)cap;
    }
  }
  last_ = out;
  return out;
}

}  // namespace prio
