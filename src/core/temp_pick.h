#pragma once
// Which number, if any, is the CPU's temperature.
//
// Windows offers no CPU temperature API. What a machine publishes through the
// firmware are ACPI thermal zones, and there can be several: a package sensor, a
// skin sensor, a battery zone, and on some boards a zone that simply repeats a
// trip point forever. Reading the first zone that answers is how an overlay ends
// up showing 96 degrees on a cool laptop while every other tool shows 60: the
// zone it happened to hit does not move.
//
// The rule here is that a reading has to behave like a reading. Over a window of
// samples, the zone that tracks the CPU is the one whose value moves while the
// load moves. If no zone moves while the load does, the machine is not telling us
// the CPU's temperature, and the honest answer is "no reading" so the UI can show
// a dash instead of a confident wrong number.
//
// Both ranges are taken over a sliding window rather than over all time: a swing
// in load from an hour ago must not make a genuinely steady zone look stuck now,
// and a zone that has been flat for the last minute is the thing worth judging.
#include <string>
#include <vector>

namespace sensors {

struct ZoneSample {
  std::wstring name;
  double c = -1;
};

// One window of samples, oldest overwritten in place.
class TempPick {
 public:
  static const int kWindow = 60;  // about a minute at one sample a second

  // Feed one poll of every zone the machine answered with, plus the CPU load at
  // that moment (-1 when unknown). Called about once a second.
  void Observe(const std::vector<ZoneSample>& zones, double cpuLoad) {
    // A zone that stops being published is forgotten, so a sensor that comes and
    // goes cannot keep a stale window alive.
    for (size_t i = 0; i < stats_.size();) {
      bool seen = false;
      for (const auto& z : zones)
        if (z.name == stats_[i].name) { seen = true; break; }
      if (!seen) stats_.erase(stats_.begin() + (long)i); else i++;
    }
    for (const auto& z : zones) {
      if (!(z.c > -20.0 && z.c < 125.0)) continue;
      Zone* s = nullptr;
      for (auto& e : stats_) if (e.name == z.name) { s = &e; break; }
      if (!s) {
        stats_.push_back(Zone());
        s = &stats_.back();
        s->name = z.name;
      }
      s->Push(z.c);
    }
    if (cpuLoad >= 0) {
      load_[loadHead_] = cpuLoad;
      loadHead_ = (loadHead_ + 1) % kWindow;
      if (loadN_ < kWindow) loadN_++;
    }
    samples_++;
    Decide();
  }

  // -1 when there is no honest reading.
  double Value() const { return value_; }
  // True when the only numbers on offer never moved while the CPU load did.
  bool Stuck() const { return stuck_; }

  void Reset() {
    stats_.clear();
    loadN_ = 0;
    loadHead_ = 0;
    samples_ = 0;
    value_ = -1;
    stuck_ = false;
  }

 private:
  struct Zone {
    std::wstring name;
    double v[kWindow] = {0};
    int head = 0;
    int n = 0;
    void Push(double c) {
      v[head] = c;
      head = (head + 1) % kWindow;
      if (n < kWindow) n++;
    }
    double Last() const { return n ? v[(head + kWindow - 1) % kWindow] : -1; }
    void Range(double* lo, double* hi) const {
      *lo = 1e9;
      *hi = -1e9;
      for (int i = 0; i < n; i++) {
        const double c = v[i];
        if (c < *lo) *lo = c;
        if (c > *hi) *hi = c;
      }
      if (!n) { *lo = -1; *hi = -1; }
    }
  };

  void LoadRange(double* lo, double* hi) const {
    *lo = 1e9;
    *hi = -1e9;
    for (int i = 0; i < loadN_; i++) {
      const double c = load_[i];
      if (c < *lo) *lo = c;
      if (c > *hi) *hi = c;
    }
    if (!loadN_) { *lo = -1; *hi = -1; }
  }

  void Decide() {
    value_ = -1;
    stuck_ = false;
    if (stats_.empty()) return;
    // A zone that has moved by at least a degree over the window is reading
    // something real. The warmest of those is the package: a skin or battery
    // zone sits below it.
    const Zone* best = nullptr;
    for (const auto& s : stats_) {
      if (s.n < 3) continue;
      double lo = 0, hi = 0;
      s.Range(&lo, &hi);
      if (hi - lo < 1.0) continue;
      if (!best || s.Last() > best->Last()) best = &s;
    }
    if (best) { value_ = best->Last(); return; }
    // Nothing moved. That is only suspicious when the load moved over the same
    // window: a machine at rest reports a steady temperature honestly. Long
    // enough to be sure, and with the load having moved at least 15 points, a
    // flat line is a dead or non-CPU zone, not a reading.
    double lo = 0, hi = 0;
    LoadRange(&lo, &hi);
    const bool loadMoved = (loadN_ > 0 && hi - lo >= 15.0);
    if (loadMoved && samples_ >= 20) { stuck_ = true; return; }
    // Still warming up, or a genuinely steady machine: the warmest zone is the
    // closest thing to the CPU that the firmware published.
    const Zone* warm = nullptr;
    for (const auto& s : stats_) {
      if (s.n < 1) continue;
      if (!warm || s.Last() > warm->Last()) warm = &s;
    }
    if (warm) value_ = warm->Last();
  }

  std::vector<Zone> stats_;
  double load_[kWindow] = {0};
  int loadN_ = 0, loadHead_ = 0;
  int samples_ = 0;
  double value_ = -1;
  bool stuck_ = false;
};

}  // namespace sensors
