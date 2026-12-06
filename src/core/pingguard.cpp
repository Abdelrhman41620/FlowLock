#include "core/pingguard.h"
#include <algorithm>
#include <cmath>
#include <vector>

void PingGuard::setThreshold(int ms) { threshold_ = ms < 5 ? 5 : (ms > 500 ? 500 : ms); }

void PingGuard::reset() {
  rtt_.clear();
  good_.clear();
  state_ = GuardState::Idle;
  normal_ = 0;
  last_ = -1;
  sent_ = lost_ = 0;
  quietProbes_ = 0;
}

double PingGuard::lossPct() const {
  if (rtt_.empty()) return 0;
  int l = 0;
  for (double v : rtt_)
    if (v < 0) l++;
  return 100.0 * (double)l / (double)rtt_.size();
}

double PingGuard::jitterMs() const {
  double sum = 0, prev = -1;
  int n = 0;
  for (double v : rtt_) {
    if (v < 0) continue;
    if (prev >= 0) {
      sum += std::fabs(v - prev);
      n++;
    }
    prev = v;
  }
  return n ? sum / n : 0;
}

double PingGuard::recentMedian() const {
  std::vector<double> v;
  int from = std::max(0, (int)rtt_.size() - kRecent);
  for (int i = from; i < (int)rtt_.size(); i++)
    if (rtt_[i] >= 0) v.push_back(rtt_[i]);
  if (v.empty()) return -1;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

bool PingGuard::spike() const {
  if ((int)rtt_.size() < kRecent) return false;  // not enough probes to judge
  if (normal_ <= 0) return false;                // no normal level learned yet
  // A lost probe is the strongest signal there is: the player sees a hitch, not
  // a slow number. Two losses in the last five probes is a real drop, not a blip.
  int lostRecent = 0;
  for (int i = (int)rtt_.size() - kRecent; i < (int)rtt_.size(); i++)
    if (rtt_[i] < 0) lostRecent++;
  if (lostRecent >= 2) return true;
  // One median, not one sample: a single 200 ms blip among four normal replies
  // must not slow anything down.
  double med = recentMedian();
  return med >= 0 && med > normal_ + (double)threshold_;
}

bool PingGuard::calm() const {
  if ((int)rtt_.size() < kQuiet) return false;
  for (int i = (int)rtt_.size() - kQuiet; i < (int)rtt_.size(); i++)
    if (rtt_[i] < 0) return false;
  double med = recentMedian();
  return med >= 0 && med <= normal_ + (double)threshold_ * 0.5;
}

bool PingGuard::add(double rttMs) {
  sent_++;
  if (rttMs < 0) lost_++;
  rtt_.push_back(rttMs < 0 ? -1 : rttMs);
  while ((int)rtt_.size() > kWindow) rtt_.pop_front();
  if (rttMs >= 0) {
    last_ = rttMs;
    // Only replies taken while the guard is idle teach the normal level: a bad
    // period must never become the new normal.
    if (state_ == GuardState::Idle) {
      good_.push_back(rttMs);
      while ((int)good_.size() > kBaseline) good_.pop_front();
    }
  }
  if (!good_.empty()) {
    std::vector<double> v(good_.begin(), good_.end());
    std::sort(v.begin(), v.end());
    normal_ = v[v.size() / 10];  // tenth percentile: the level the line holds when it is fine
  }

  GuardState before = state_;
  switch (state_) {
    case GuardState::Idle:
      if (spike()) state_ = GuardState::Clamping;
      break;
    case GuardState::Clamping:
      if (calm()) {
        state_ = GuardState::Idle;
      } else if (!busy_) {
        // Ping is bad and nothing of ours is sending: slowing apps cannot help,
        // so stop slowing them and say where the problem is instead.
        if (++quietProbes_ >= 10) state_ = GuardState::LineAtFault;
      } else {
        quietProbes_ = 0;
      }
      break;
    case GuardState::LineAtFault:
      if (calm()) state_ = GuardState::Idle;
      break;
  }
  if (state_ != before) quietProbes_ = 0;
  return state_ != before;
}
