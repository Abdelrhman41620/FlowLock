#pragma once
#include <cmath>
#include <ostream>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/priority.h"

// CI check of the priority scheduler: synthetic traffic in, caps out.
inline int RunPriorityTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
  };
  const double MB = 1024.0 * 1024.0;
  const double L = 10 * MB;
  using Caps = std::unordered_map<uint32_t, prio::Caps>;
  auto mk = [](uint32_t id, int level, double down, double up, bool eligible = true) {
    prio::App a;
    a.id = id;
    a.level = level;
    a.down = down;
    a.up = up;
    a.idleSec = 0;
    a.eligible = eligible;
    return a;
  };
  // Two updates half a second apart: a level needs two busy ticks to count.
  auto step = [&](prio::Scheduler& s, double t, double lineD, const std::vector<prio::App>& apps) {
    s.update(t, lineD, 2 * MB, apps);
    return s.update(t + 0.5, lineD, 2 * MB, apps);
  };
  auto cd = [](const Caps& m, uint32_t id) {
    auto it = m.find(id);
    return it == m.end() ? 0.0 : (double)it->second.down;
  };
  auto n = [](double v) { return std::to_string((long long)v); };
  {
    prio::Scheduler s;
    auto r = step(s, 10, L, {mk(1, prio::Normal, 8 * MB, 0), mk(2, prio::Normal, 1 * MB, 0)});
    check("same-level-nothing-slowed", r.empty(), "caps=" + std::to_string(r.size()));
  }
  {
    prio::Scheduler s;
    auto r = step(s, 10, L, {mk(1, prio::Critical, 100 * 1024, 20 * 1024), mk(2, prio::Normal, 9 * MB, 0)});
    double want = L * 0.85 - 100 * 1024;
    check("critical-sending-slows-normal", std::abs(cd(r, 2) - want) < 2048, "cap=" + n(cd(r, 2)) + " want=" + n(want));
    check("critical-never-slowed", r.find(1) == r.end(), "critical not in caps");
    check("headroom-left", cd(r, 2) + 100 * 1024 <= L * 0.86, "sum below 86% of the line");
  }
  {
    prio::Scheduler s;
    auto r = step(s, 10, L, {mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Low, 9 * MB, 0), mk(3, prio::Normal, 9 * MB, 0)});
    check("low-gets-less-than-normal", cd(r, 2) > 0 && cd(r, 2) < cd(r, 3), "low=" + n(cd(r, 2)) + " normal=" + n(cd(r, 3)));
    check("low-has-floor", cd(r, 2) >= L * 0.02 - 1, "low=" + n(cd(r, 2)));
  }
  {
    prio::Scheduler s;
    auto busy = std::vector<prio::App>{mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Normal, 9 * MB, 0)};
    auto quiet = std::vector<prio::App>{mk(1, prio::Critical, 0, 0), mk(2, prio::Normal, 9 * MB, 0)};
    step(s, 10, L, busy);
    auto r1 = step(s, 11, L, quiet);
    check("short-gap-keeps-clamp", cd(r1, 2) > 0, "under 2s quiet");
    auto r2 = step(s, 14, L, quiet);
    check("quiet-critical-releases", r2.empty(), "3s quiet: caps=" + std::to_string(r2.size()));
  }
  {
    prio::Scheduler s;
    bool everOff = false;
    for (int i = 0; i < 12; i++) {
      double rate = (i % 2) ? 0.0 : 100 * 1024.0;  // a game that sends every other half second
      auto r = s.update(10 + i * 0.5, L, 2 * MB, {mk(1, prio::Critical, rate, 0), mk(2, prio::Normal, 9 * MB, 0)});
      if (i >= 3 && cd(r, 2) == 0) everOff = true;
    }
    check("bursty-game-no-flicker", !everOff, "clamp stayed on across 6 s of bursts");
  }
  {
    prio::Scheduler s;
    step(s, 10, L, {mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Normal, 9 * MB, 0)});
    double before = cd(s.update(11, L, 2 * MB, {mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Normal, 9 * MB, 0)}), 2);
    double after = cd(s.update(11.5, L, 2 * MB, {mk(1, prio::Critical, 6 * MB, 0), mk(2, prio::Normal, 9 * MB, 0)}), 2);
    check("cap-falls-gently", after >= before * 0.70 - 1 && after < before, "before=" + n(before) + " after=" + n(after));
    double last = after;
    for (int i = 0; i < 10; i++) last = cd(s.update(12 + i * 0.5, L, 2 * MB, {mk(1, prio::Critical, 6 * MB, 0), mk(2, prio::Normal, 9 * MB, 0)}), 2);
    double want = L * 0.85 - 6 * MB;
    check("cap-reaches-target", last <= want * 1.1 && last >= want * 0.9, "last=" + n(last) + " want=" + n(want));
  }
  {
    prio::Scheduler s;
    auto game = mk(1, prio::Critical, 10 * 1024, 2 * 1024);  // a quiet game
    game.alwaysActive = true;
    auto r = step(s, 10, L, {game, mk(2, prio::Normal, 9 * MB, 0)});
    check("quiet-game-still-protected", cd(r, 2) > 0, "10 KB/s game keeps the clamp on");
  }
  {
    prio::Scheduler s;
    double small = 2 * MB;  // a 2 MB/s line: the reserve is the 450 KB/s floor
    auto r = step(s, 10, small, {mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Normal, 1.5 * MB, 0)});
    check("small-line-reserve-floor", cd(r, 2) > 0 && cd(r, 2) <= small - 450 * 1024, "cap=" + n(cd(r, 2)));
  }
  {
    prio::Scheduler s;
    auto r = step(s, 10, 0, {mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Normal, 9 * MB, 0)});
    check("unknown-line-slows-nothing", r.empty(), "line=0");
  }
  {
    prio::Scheduler s;
    auto r = step(s, 10, L, {mk(1, prio::Critical, 100 * 1024, 0), mk(2, prio::Normal, 9 * MB, 0, false)});
    check("ineligible-never-slowed", r.empty(), "protected app left alone");
  }
  {
    prio::Scheduler s;
    auto r = step(s, 10, L, {mk(1, prio::High, 100 * 1024, 0), mk(2, prio::Critical, 100 * 1024, 0), mk(3, prio::Normal, 9 * MB, 0)});
    check("high-yields-to-critical", cd(r, 1) > 0, "High is slowed by an active Critical");
    check("critical-still-free", r.find(2) == r.end(), "critical free");
  }
  {
    prio::Scheduler s;
    auto r = step(s, 10, L, {mk(1, prio::Critical, 0, 100 * 1024), mk(2, prio::Normal, 9 * MB, 1 * MB)});
    check("directions-are-independent", cd(r, 2) == 0 && r.count(2) && r.at(2).up > 0, "upload clamp only");
  }
  {
    prio::Scheduler s;
    auto idle = mk(2, prio::Normal, 0, 0);
    idle.idleSec = 600;
    auto r = step(s, 10, L, {mk(1, prio::Critical, 100 * 1024, 0), idle});
    check("long-quiet-app-left-alone", r.empty(), "idle 10 min");
  }
  return fails ? 1 : 0;
}

