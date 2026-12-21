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
#include <string>
#include <vector>

namespace sensors {

struct ZoneSample {
  std::wstring name;
  double c = -1;
};

struct ZoneStat {
  std::wstring name;
  double last = -1;
  double lo = 1e9;
  double hi = -1e9;
  int n = 0;
};

// Picks the CPU temperature from the zones a machine publishes.
//
// Not thread safe on its own; the sensor thread owns it.
class TempPick {
 public:
  // Feed one poll of every zone the machine answered with, plus the CPU load at
  // that moment (-1 when unknown). Called about once a second.
  void Observe(const std::vector<ZoneSample>& zones, double cpuLoad) {
    // A zone that stops being published is forgotten, so a sensor that comes and
    // goes cannot keep a stale range alive.
    for (size_t i = 0; i < stats_.size();) {
      bool seen = false;
      for (const auto& z : zones)
        if (z.name == stats_[i].name) { seen = true; break; }
      if (!seen) stats_.erase(stats_.begin() + (long)i); else i++;
    }
    for (const auto& z : zones) {
      if (!(z.c > -20.0 && z.c < 125.0)) continue;
      ZoneStat* s = nullptr;
      for (auto& e : stats_) if (e.name == z.name) { s = &e; break; }
      if (!s) { stats_.push_back({z.name, z.c, z.c, z.c, 1}); continue; }
      s->last = z.c;
      if (z.c < s->lo) s->lo = z.c;
      if (z.c > s->hi) s->hi = z.c;
      if (s->n < 1000000) s->n++;
    }
    if (cpuLoad >= 0) {
      if (loadLo_ > 1e8 || cpuLoad < loadLo_) loadLo_ = cpuLoad;
      if (cpuLoad > loadHi_) loadHi_ = cpuLoad;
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
    loadLo_ = loadHi_ = -1;
    samples_ = 0;
    value_ = -1;
    stuck_ = false;
  }

 private:
  void Decide() {
    value_ = -1;
    stuck_ = false;
    if (stats_.empty()) return;
    // A zone that has moved by at least a degree is reading something real. The
    // busiest one is the package: a skin or battery zone sits below it.
    const ZoneStat* best = nullptr;
    for (const auto& s : stats_) {
      if (s.n < 3) continue;
      if (s.hi - s.lo < 1.0) continue;
      if (!best || s.last > best->last) best = &s;
    }
    if (best) { value_ = best->last; return; }
    // Nothing moved. That is only suspicious when the load moved: a machine at
    // rest reports a steady temperature honestly. Long enough to be sure, and
    // with the load having moved at least 15 points, a flat line is a dead or
    // non-CPU zone, not a reading.
    const bool loadMoved = (loadLo_ >= 0 && loadHi_ - loadLo_ >= 15.0);
    if (loadMoved && samples_ >= 20) { stuck_ = true; return; }
    // Still warming up, or a genuinely steady machine: the highest zone is the
    // closest thing to the CPU that the firmware published.
    const ZoneStat* hi = nullptr;
    for (const auto& s : stats_) {
      if (s.n < 1) continue;
      if (!hi || s.last > hi->last) hi = &s;
    }
    if (hi) value_ = hi->last;
  }

  std::vector<ZoneStat> stats_;
  double loadLo_ = -1, loadHi_ = -1;
  int samples_ = 0;
  double value_ = -1;
  bool stuck_ = false;
};

}  // namespace sensors
