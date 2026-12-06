#pragma once
#include <deque>

// Ping Guard's decision logic, with no Windows calls in it, so CI can feed it
// synthetic probes (--ping-selftest) and prove what it does: when it starts
// slowing background apps, when it lets them go, and when it refuses to blame
// them at all.
//
// The guard watches two things on every probe: the round-trip time and whether
// the target answered at all. Latency alone misses what a player actually
// feels (packets dropping); loss alone misses a clean line that queues.
enum class GuardState {
  Idle,        // watching, nothing slowed
  Clamping,    // background apps that are sending are being slowed
  LineAtFault  // ping is bad and nothing of ours is sending: the line, not us
};

class PingGuard {
 public:
  static constexpr int kWindow = 60;     // probes kept for loss and jitter (30 s at two a second)
  static constexpr int kBaseline = 120;  // replies kept to learn the normal level
  static constexpr int kRecent = 5;      // probes that decide a trigger
  static constexpr int kQuiet = 8;       // clean probes that release the clamp

  void setThreshold(int ms);
  int threshold() const { return threshold_; }

  // One probe. rttMs < 0 means the target did not answer. Returns true when the
  // state changed, so the caller can log it.
  bool add(double rttMs);
  void reset();
  // Keep learning the normal level but never act: what happens when the user
  // switches the guard off.
  void disarm() {
    state_ = GuardState::Idle;
    quietProbes_ = 0;
  }

  // The engine reports whether any background app was sending while the clamp
  // was on. When none was, slowing apps cannot be the fix.
  void setBusy(bool anyBackgroundAppSending) { busy_ = anyBackgroundAppSending; }

  GuardState state() const { return state_; }
  bool clamping() const { return state_ == GuardState::Clamping; }
  bool lineAtFault() const { return state_ == GuardState::LineAtFault; }
  double normalMs() const { return normal_; }  // the level the line holds when it is fine
  double lastMs() const { return last_; }
  double lossPct() const;
  double jitterMs() const;
  int sent() const { return sent_; }
  int lost() const { return lost_; }

 private:
  bool spike() const;
  bool calm() const;
  double recentMedian() const;

  std::deque<double> rtt_;   // recent probes, -1 for a lost one
  std::deque<double> good_;  // replies taken while idle: what "normal" means
  GuardState state_ = GuardState::Idle;
  int threshold_ = 15;
  double normal_ = 0;
  double last_ = -1;
  bool busy_ = false;
  int sent_ = 0, lost_ = 0;
  int quietProbes_ = 0;  // consecutive probes with nothing of ours sending
};
