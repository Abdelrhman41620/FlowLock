#include "core/quota.h"

#include <algorithm>
#include <sstream>

namespace quota {
namespace {

// Days since 1970-01-01 for a civil date (proleptic Gregorian). Howard Hinnant's algorithm.
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

void CivilFromDays(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t yy = (int64_t)yoe + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yy + (m <= 2));
}

int64_t FloorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

}  // namespace

int64_t PeriodId(const LocalTime& t, int period, int resetDay, int resetHour) {
  resetHour = std::clamp(resetHour, 0, 23);
  // Wall-clock minutes since the epoch, treating local time as continuous. A
  // daylight-saving shift moves a reset by an hour on two days a year.
  int64_t mins = DaysFromCivil(t.year, (unsigned)t.month, (unsigned)t.day) * 1440 + t.hour * 60 + t.minute;
  mins -= (int64_t)resetHour * 60;
  int64_t days = FloorDiv(mins, 1440);
  switch (period) {
    case Daily:
      return days;
    case Weekly: {
      // 1970-01-01 was a Thursday (4). Shift so the chosen weekday starts a week.
      int wd = std::clamp(resetDay, 0, 6);
      return FloorDiv(days + 4 - wd, 7);
    }
    default: {
      int rd = std::clamp(resetDay, 1, 28);
      int y, m, d;
      CivilFromDays(days - (rd - 1), y, m, d);
      return (int64_t)y * 12 + (m - 1);
    }
  }
}

void Tracker::configure(const std::vector<Def>& defs) {
  defs_ = defs;
  std::map<std::string, State> keep;
  std::map<std::string, uint64_t> keepExtra;
  for (const Def& d : defs_) {
    auto it = st_.find(d.id);
    if (it != st_.end()) keep[d.id] = it->second;
    // A quota that was removed takes its top-up record with it: a quota added
    // back under the same id must hand out its top-up again, and a file that
    // still names a quota nobody has would be a record of a quota that is gone.
    auto ux = usedExtra_.find(d.id);
    if (ux != usedExtra_.end()) keepExtra[d.id] = ux->second;
  }
  st_.swap(keep);
  usedExtra_.swap(keepExtra);
}

void Tracker::add(const std::string& app, uint64_t down, uint64_t up) {
  Pending& p = pend_[app];
  p.down += down;
  p.up += up;
}

void Tracker::addMachine(uint64_t down, uint64_t up) { add("*", down, up); }

std::vector<Event> Tracker::tick(const LocalTime& now) {
  std::vector<Event> ev;
  for (const Def& d : defs_) {
    State& s = st_[d.id];
    int64_t pid = PeriodId(now, d.period, d.resetDay, d.resetHour);
    if (s.period != pid) {
      s = State();
      s.period = pid;
    }
    if (!s.extraApplied && d.extraBytes > 0) {
      auto ux = usedExtra_.find(d.id);
      bool already = ux != usedExtra_.end() && ux->second == d.extraBytes;
      if (!already) {
        s.extra = d.extraBytes;
        s.extraApplied = true;
        usedExtra_[d.id] = d.extraBytes;
      }
    }
    if (!d.enabled) continue;
    auto it = pend_.find(d.app);
    if (it != pend_.end()) {
      uint64_t add = d.dir == DownOnly ? it->second.down : d.dir == UpOnly ? it->second.up : it->second.down + it->second.up;
      s.used += add;
    }
    uint64_t limit = d.limitBytes + s.extra;
    if (limit == 0) continue;
    for (int pct : {75, 90, 98}) {
      if (s.warnedPct < pct && s.used * 100 >= limit * (uint64_t)pct && s.used < limit) {
        s.warnedPct = pct;
        ev.push_back({d.id, d.app, EventKind::Warn, pct, s.used, limit, d.action});
      }
    }
    // A top-up, or any change that lifts the limit above what the app has used,
    // takes the block off again: the app goes back online the moment it has room,
    // without waiting for the period to end or for a manual reset.
    if (s.reached && s.used < limit) {
      s.reached = false;
      int passed = 0;
      for (int pct : {75, 90, 98})
        if (s.used * 100 >= limit * (uint64_t)pct) passed = pct;
      s.warnedPct = passed;  // no second warning for a line already crossed
    }
    if (!s.reached && s.used >= limit) {
      s.reached = true;
      s.warnedPct = 100;
      ev.push_back({d.id, d.app, EventKind::Reached, 100, s.used, limit, d.action});
    }
  }
  pend_.clear();
  return ev;
}

bool Tracker::anyReached() const {
  for (const Def& d : defs_) {
    auto it = st_.find(d.id);
    if (d.enabled && it != st_.end() && it->second.reached) return true;
  }
  return false;
}

bool Tracker::blocked(const std::string& app) const {
  for (const Def& d : defs_) {
    if (!d.enabled || d.action != Block || (d.app != app && d.app != "*")) continue;
    auto it = st_.find(d.id);
    if (it != st_.end() && it->second.reached) return true;
  }
  return false;
}

bool Tracker::machineBlocked() const {
  for (const Def& d : defs_) {
    if (!d.enabled || d.action != Block || d.app != "*") continue;
    auto it = st_.find(d.id);
    if (it != st_.end() && it->second.reached) return true;
  }
  return false;
}

int64_t Tracker::blockRoom(const std::string& app, int dir) const {
  int64_t best = -1;
  for (const Def& d : defs_) {
    if (!d.enabled || d.action != Block || d.app != app || d.dir != dir || d.limitBytes == 0) continue;
    auto it = st_.find(d.id);
    uint64_t used = it == st_.end() ? 0 : it->second.used;
    // The limit the user sees is the base plus whatever they topped up.
    const uint64_t limit = d.limitBytes + (it == st_.end() ? 0 : it->second.extra);
    int64_t room = used >= limit ? 0 : (int64_t)(limit - used);
    best = best < 0 ? room : std::min(best, room);
  }
  return best;
}

uint64_t Tracker::throttleBps(const std::string& app) const {
  uint64_t out = 0;
  for (const Def& d : defs_) {
    if (!d.enabled || d.action != Throttle || (d.app != app && d.app != "*")) continue;
    auto it = st_.find(d.id);
    if (it == st_.end() || !it->second.reached) continue;
    uint64_t v = std::max<uint64_t>(d.throttleBps, 200ull * 1024ull);  // the floor the shaper holds
    out = out == 0 ? v : std::min(out, v);
  }
  return out;
}

std::vector<Status> Tracker::status() const {
  std::vector<Status> out;
  for (const Def& d : defs_) {
    Status s;
    s.id = d.id;
    s.app = d.app;
    auto it0 = st_.find(d.id);
    s.limit = d.limitBytes + (it0 == st_.end() ? 0 : it0->second.extra);
    s.action = d.action;
    auto it = st_.find(d.id);
    if (it != st_.end()) {
      s.used = it->second.used;
      s.reached = it->second.reached;
    }
    out.push_back(s);
  }
  return out;
}

void Tracker::reset(const std::string& id) {
  auto it = st_.find(id);
  if (it != st_.end()) {
    int64_t p = it->second.period;
    it->second = State();
    it->second.period = p;
  }
}

std::string Tracker::save() const {
  std::ostringstream o;
  for (const auto& kv : st_)
    o << kv.first << ' ' << kv.second.period << ' ' << kv.second.used << ' ' << kv.second.warnedPct << ' '
      << kv.second.reached << ' ' << kv.second.extra << ' ' << (kv.second.extraApplied ? 1 : 0) << '\n';
  return o.str();
}

// One line per quota, read field by field with the last two optional, so a file
// written by an older build still loads. The top-up has to come back with the
// rest: a top-up that vanishes on restart looks like the app stole the data the
// user paid for.
void Tracker::load(const std::string& text) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    std::string id;
    if (!(ls >> id)) continue;
    long long period = -1;
    unsigned long long used = 0;
    int w = 0, r = 0;
    if (!(ls >> period >> used >> w >> r)) continue;
    State s;
    s.period = period;
    s.used = used;
    s.warnedPct = w;
    s.reached = r != 0;
    unsigned long long extra = 0;
    int applied = 0;
    if (ls >> extra) s.extra = extra;
    if (ls >> applied) s.extraApplied = applied != 0;
    // Remember that this amount was already handed out, so the config's top-up
    // is not applied a second time after a restart.
    if (s.extraApplied && s.extra > 0) usedExtra_[id] = s.extra;
    st_[id] = s;
  }
}

}  // namespace quota
