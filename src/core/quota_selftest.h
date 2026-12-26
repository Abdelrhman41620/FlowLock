#pragma once
#include <ostream>
#include <string>
#include "core/quota.h"

// CI check of the quota logic with a fake clock: resets land where they should,
// each level fires once, actions follow the reached state, usage survives a save.
inline int RunQuotaTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << d << "\n";
  };
  using namespace quota;
  const uint64_t MB = 1024ull * 1024ull;
  auto lt = [](int y, int mo, int d, int h = 12, int mi = 0) {
    LocalTime t;
    t.year = y; t.month = mo; t.day = d; t.hour = h; t.minute = mi;
    return t;
  };
  // Period ids
  check("monthly-same-month", PeriodId(lt(2026, 12, 6), Monthly, 1, 0) == PeriodId(lt(2026, 12, 31, 23, 59), Monthly, 1, 0), "6 Dec and 31 Dec");
  check("monthly-new-month", PeriodId(lt(2026, 12, 31, 23, 59), Monthly, 1, 0) != PeriodId(lt(2027, 1, 1, 0, 0), Monthly, 1, 0), "midnight 1 Jan");
  check("monthly-reset-day-15-before", PeriodId(lt(2026, 12, 14, 23, 0), Monthly, 15, 0) == PeriodId(lt(2026, 11, 20), Monthly, 15, 0), "14 Dec is still the period that began 15 Nov");
  check("monthly-reset-day-15-after", PeriodId(lt(2026, 12, 15, 0, 0), Monthly, 15, 0) != PeriodId(lt(2026, 12, 14, 23, 59), Monthly, 15, 0), "15 Dec starts a new one");
  check("monthly-reset-hour", PeriodId(lt(2026, 12, 1, 5, 59), Monthly, 1, 6) == PeriodId(lt(2026, 11, 20), Monthly, 1, 6), "1 Dec 05:59 with reset at 06:00 is still November's");
  check("monthly-year-wrap", PeriodId(lt(2027, 1, 10), Monthly, 15, 0) == PeriodId(lt(2026, 12, 20), Monthly, 15, 0), "10 Jan belongs to the period begun 15 Dec");
  check("daily-reset-hour", PeriodId(lt(2026, 12, 6, 3, 59), Daily, 0, 4) == PeriodId(lt(2026, 12, 5, 20), Daily, 0, 4) && PeriodId(lt(2026, 12, 6, 4, 0), Daily, 0, 4) != PeriodId(lt(2026, 12, 6, 3, 59), Daily, 0, 4), "04:00");
  // 6 Dec 2026 is a Sunday (weekday 0); 7 Dec a Monday.
  check("weekly-sunday-reset", PeriodId(lt(2026, 12, 5), Weekly, 0, 0) != PeriodId(lt(2026, 12, 6), Weekly, 0, 0) && PeriodId(lt(2026, 12, 6), Weekly, 0, 0) == PeriodId(lt(2026, 12, 12), Weekly, 0, 0), "Sun-Sat");
  check("weekly-monday-reset", PeriodId(lt(2026, 12, 6), Weekly, 1, 0) == PeriodId(lt(2026, 12, 1), Weekly, 1, 0) && PeriodId(lt(2026, 12, 7), Weekly, 1, 0) != PeriodId(lt(2026, 12, 6), Weekly, 1, 0), "Mon-Sun");

  auto def = [&](const char* id, const char* app, uint64_t mb, int action, int dir = Both) {
    Def d;
    d.id = id; d.app = app; d.limitBytes = mb * MB; d.action = action; d.dir = dir;
    d.period = Monthly; d.resetDay = 1; d.resetHour = 0; d.throttleBps = 100 * 1024;
    return d;
  };
  {
    Tracker t;
    t.configure({def("a", "chrome.exe", 100, Block)});
    t.tick(lt(2026, 12, 6));
    t.add("chrome.exe", 70 * MB, 0);
    auto e = t.tick(lt(2026, 12, 6, 12, 1));
    check("under-75-no-event", e.empty() && !t.blocked("chrome.exe"), "70 of 100");
    t.add("chrome.exe", 5 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 2));
    check("warn-at-75", e.size() == 1 && e[0].kind == EventKind::Warn && e[0].pct == 75, "75 of 100");
    t.add("chrome.exe", 1 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 3));
    check("warn-once", e.empty(), "76 of 100");
    t.add("chrome.exe", 14 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 4));
    check("warn-at-90", e.size() == 1 && e[0].pct == 90, "90 of 100");
    t.add("chrome.exe", 8 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 5));
    check("warn-at-98", e.size() == 1 && e[0].pct == 98, "98 of 100");
    t.add("chrome.exe", 1 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 6));
    check("no-repeat-98", e.empty(), "99 of 100");
    t.add("chrome.exe", 20 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 7));
    check("reached-blocks", e.size() == 1 && e[0].kind == EventKind::Reached && t.blocked("chrome.exe"), "119 of 100");
    check("other-app-free", !t.blocked("firefox.exe"), "app quota is per app");
    t.add("chrome.exe", 5 * MB, 0);
    e = t.tick(lt(2026, 12, 6, 12, 5));
    check("reached-once", e.empty(), "no second event");
    std::string saved = t.save();
    Tracker t2;
    t2.configure({def("a", "chrome.exe", 100, Block)});
    t2.load(saved);
    t2.tick(lt(2026, 12, 6, 12, 6));
    check("usage-survives-restart", t2.blocked("chrome.exe"), "reloaded as reached");
    t2.tick(lt(2027, 1, 1, 0, 0));
    check("reset-on-schedule-unblocks", !t2.blocked("chrome.exe") && t2.status()[0].used == 0, "1 Jan");
    t.tick(lt(2027, 1, 1, 0, 1));
    t.add("chrome.exe", 10 * MB, 0);
    e = t.tick(lt(2027, 1, 1, 0, 2));
    check("new-period-counts-from-zero", !t.blocked("chrome.exe") && t.status()[0].used == 10 * MB, "10 MB in January");
  }
  {
    Tracker t;
    t.configure({def("d", "game.exe", 50, Notify, DownOnly)});
    t.tick(lt(2026, 12, 6));
    t.add("game.exe", 10 * MB, 500 * MB);
    t.tick(lt(2026, 12, 6, 12, 1));
    check("direction-down-only", t.status()[0].used == 10 * MB, "upload ignored");
    t.add("game.exe", 60 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 2));
    check("notify-never-limits", t.anyReached() && !t.blocked("game.exe") && t.throttleBps("game.exe") == 0, "notify only");
  }
  {
    // A top-up bought mid-period raises this period's limit only.
    Tracker t;
    Def d = def("t", "app.exe", 100, Block);
    d.extraBytes = 50 * MB;
    t.configure({d});
    t.tick(lt(2026, 12, 6));
    t.add("app.exe", 120 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 1));
    check("topup-raises-limit", !t.blocked("app.exe") && t.status()[0].limit == 150 * MB, "120 of 150");
    t.add("app.exe", 40 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 2));
    check("topup-still-ends", t.blocked("app.exe"), "160 of 150");
    t.tick(lt(2027, 1, 1, 0, 0));
    check("topup-clears-next-period", !t.blocked("app.exe") && t.status()[0].limit == 100 * MB, "1 Jan");
  }
  {
    Tracker t;
    t.configure({def("m", "*", 10, Throttle)});
    t.tick(lt(2026, 12, 6));
    t.addMachine(20 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 1));
    // The quota carries 100 KB/s, which an older config can still hold; what the
    // shaper is handed is the floor, because below it nothing is actually held.
    check("machine-throttle-applies-to-all", t.throttleBps("any.exe") == 200 * 1024 && !t.machineBlocked(), "100 stored, 200 applied (the floor)");
    t.reset("m");
    check("manual-reset", t.throttleBps("any.exe") == 0, "cleared");
  }
  {
    Tracker t;
    t.configure({def("r", "app.exe", 100, Block), def("r2", "app.exe", 50, Block, DownOnly)});
    t.tick(lt(2026, 12, 6));
    t.add("app.exe", 30 * MB, 10 * MB);
    t.tick(lt(2026, 12, 6, 12, 1));
    check("block-room-both", t.blockRoom("app.exe", Both) == (int64_t)(60 * MB), "100 - 40 MB");
    check("block-room-down", t.blockRoom("app.exe", DownOnly) == (int64_t)(20 * MB), "50 - 30 MB");
    check("block-room-none", t.blockRoom("app.exe", UpOnly) == -1 && t.blockRoom("other.exe", Both) == -1, "no such quota");
  }
  {
    Tracker t;
    Def d = def("x", "app.exe", 10, Block);
    d.enabled = false;
    t.configure({d});
    t.tick(lt(2026, 12, 6));
    t.add("app.exe", 100 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 1));
    check("disabled-quota-does-nothing", !t.blocked("app.exe"), "disabled");
  }
  {
    // A top-up bought mid-period must survive a restart, and must not be handed
    // out a second time when it does.
    Tracker t;
    Def d = def("k", "app.exe", 100, Block);
    d.extraBytes = 50 * MB;
    t.configure({d});
    t.tick(lt(2026, 12, 6));
    t.add("app.exe", 120 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 1));
    std::string saved = t.save();
    Tracker t2;
    t2.configure({d});
    t2.load(saved);
    t2.tick(lt(2026, 12, 6, 12, 2));
    check("topup-survives-restart", t2.status()[0].limit == 150 * MB, "still 150, not back to 100");
    check("topup-not-granted-twice", t2.status()[0].limit == 150 * MB && !t2.blocked("app.exe"), "150, not 200");
  }
  {
    // Two quotas, both of which must come back: the older file format lost
    // everything after the first line.
    Tracker t;
    t.configure({def("p", "one.exe", 100, Block), def("q", "two.exe", 200, Block)});
    t.tick(lt(2026, 12, 6));
    t.add("one.exe", 100 * MB, 0);
    t.add("two.exe", 150 * MB, 0);
    t.tick(lt(2026, 12, 6, 12, 1));
    Tracker t2;
    t2.configure({def("p", "one.exe", 100, Block), def("q", "two.exe", 200, Block)});
    t2.load(t.save());
    t2.tick(lt(2026, 12, 6, 12, 2));
    check("both-quotas-reload", t2.blocked("one.exe") && !t2.blocked("two.exe"), "100 of 100 blocked, 150 of 200 not");
  }
  return fails ? 1 : 0;
}
