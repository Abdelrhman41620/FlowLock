#include "core/priority.h"

#include <algorithm>
#include <cmath>

namespace prio {

static int Pop4(unsigned char v) { return (v & 1) + ((v >> 1) & 1) + ((v >> 2) & 1) + ((v >> 3) & 1); }

double FloorShare(int level) {
  switch (level) {
    case High: return 0.12;
    case Normal: return 0.05;
    case Low: return 0.02;
    default: return 0.0;
  }
}

void Scheduler::reset() {
  for (int d = 0; d < 2; d++)
    for (int l = 0; l < kLevels; l++) {
      active_[d][l] = false;
      hist_[d][l] = 0;
      belowSince_[d][l] = 0;
    }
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
      if (rate > kExitBps) {
        moving[a.level] += rate;
        busyApps[a.level]++;
      }
      // A running game counts as sending even when it is quiet: a player who is
      // dead or in a menu still needs the line free, and 10 KB/s of game traffic
      // must not read as "the game stopped".
      if (a.alwaysActive && a.level == Critical) {
        moving[a.level] += kEnterBps;
        busyApps[a.level]++;
      }
    }
    bool active[kLevels];
    for (int l = 0; l < kLevels; l++) {
      // The last four updates as bits: a level turns active when two of them were
      // busy, which a steady sender does in one second and a bursty game does too.
      hist_[dir][l] = (unsigned char)(((hist_[dir][l] << 1) | (moving[l] >= kEnterBps ? 1 : 0)) & 0x0f);
      if (moving[l] >= kEnterBps) {
        belowSince_[dir][l] = 0;
        if (Pop4(hist_[dir][l]) >= 2) active_[dir][l] = true;
      } else {
        if (moving[l] < kExitBps) {
          if (belowSince_[dir][l] == 0) belowSince_[dir][l] = now;
          if (active_[dir][l] && now - belowSince_[dir][l] >= kExitSec) active_[dir][l] = false;
        } else {
          belowSince_[dir][l] = 0;
        }
      }
      active[l] = active_[dir][l];
    }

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
      // The reserve is a share of the line, but never less than 450 KB/s: on a
      // small line a share alone is eaten by a single screen share or a Windows
      // update burst, and the game feels it.
      double reserve = std::max(L * kHeadroom, 450.0 * 1024.0);
      double budget = L - reserve - higherMoving;
      double floorBps = std::max(L * FloorShare(a.level), 24.0 * 1024.0);
      int n = std::max(1, busyApps[a.level] + (rate > kExitBps ? 0 : 1));
      double cap = std::max(floorBps, budget / n);
      cap = std::min(cap, L);
      // Slew: move from the cap in force toward the target gently.
      auto prevIt = last_.find(a.id);
      double cur = prevIt == last_.end() ? 0 : (double)(dir == 0 ? prevIt->second.down : prevIt->second.up);
      if (cur > 0) {
        double next = cap < cur ? std::max(cap, kMaxFall * cur)
                                : std::min(cap, cur + kRiseShare * (cap - cur) + kRiseLine * L);
        if (std::abs(next - cur) / cur < 0.05 && std::abs(next - cur) < 32.0 * 1024.0) next = cur;
        cap = next;
      }
      Caps& c = out[a.id];
      (dir == 0 ? c.down : c.up) = (uint64_t)cap;
    }
  }
  last_ = out;
  return out;
}

}  // namespace prio
