#pragma once
#include <ostream>
#include <string>
#include <vector>
#include "core/temp_pick.h"

// CI check of the rule that decides which thermal zone, if any, is the CPU's
// temperature. No WMI, no hardware: the same picker the sensor thread uses, fed
// by hand with the shapes real machines publish.
inline int RunSensorsTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << n << " " << d << "\n";
  };
  using sensors::ZoneSample;

  // The machine he reported: one zone pinned near 96 that never moves, and the
  // real package zone underneath it, moving with the load.
  {
    sensors::TempPick p;
    for (int i = 0; i < 40; i++) {
      const double load = (i % 20 < 10) ? 8.0 : 85.0;
      const double pkg = (i % 20 < 10) ? 52.0 : 71.0;
      std::vector<ZoneSample> two;
      two.push_back(ZoneSample{L"TZ01", 96.0});
      two.push_back(ZoneSample{L"TZ02", pkg});
      p.Observe(two, load);
    }
    check("zone-that-moves-wins", !p.Stuck() && p.Value() > 68.0 && p.Value() < 74.0,
          "a zone pinned at 96 next to a package zone moving 52-71 reads the package");
  }
  // Every zone flat while the CPU load swings: no reading, so the UI shows a dash.
  {
    sensors::TempPick p;
    for (int i = 0; i < 40; i++) p.Observe({ZoneSample{L"TZ01", 96.0}}, (i % 20 < 10) ? 5.0 : 90.0);
    check("flat-zone-refused", p.Stuck() && p.Value() < 0,
          "one zone that never moves while the load moves is not a reading");
  }
  // A quiet machine is a different thing: a steady number with a steady load is
  // honest, and it is shown.
  {
    sensors::TempPick p;
    for (int i = 0; i < 40; i++) p.Observe({ZoneSample{L"TZ01", 44.0}}, 6.0);
    check("steady-machine-shown", !p.Stuck() && p.Value() > 43.0 && p.Value() < 45.0,
          "a steady zone under a steady load is a reading");
  }
  // Warm-up: before there is a window to judge, the highest published zone is
  // shown rather than a dash, so the strip is not empty for the first seconds.
  {
    sensors::TempPick p;
    p.Observe({ZoneSample{L"TZ01", 61.0}}, 20.0);
    check("warmup-shows", p.Value() > 60.0 && p.Value() < 62.0, "first sample is shown");
  }
  // A zone that stops being published is forgotten, so a hot zone that vanished
  // cannot hold the reading up.
  {
    sensors::TempPick p;
    for (int i = 0; i < 10; i++) {
      std::vector<ZoneSample> two;
      two.push_back(ZoneSample{L"TZ01", 50.0});
      two.push_back(ZoneSample{L"TZ02", 90.0 + (double)i});
      p.Observe(two, 40.0);
    }
    for (int i = 0; i < 10; i++) {
      std::vector<ZoneSample> one;
      one.push_back(ZoneSample{L"TZ01", 50.0 + (double)(i % 2)});
      p.Observe(one, 40.0);
    }
    check("gone-zone-forgotten", p.Value() < 60.0, "a zone that disappears stops being read");
  }
  // Nothing published at all: no reading, never a made-up number.
  {
    sensors::TempPick p;
    p.Observe({}, 30.0);
    check("no-zones", p.Value() < 0 && !p.Stuck(), "no thermal zone means no reading");
  }
  // Implausible values are dropped rather than shown.
  {
    sensors::TempPick p;
    for (int i = 0; i < 5; i++) {
      std::vector<ZoneSample> two;
      two.push_back(ZoneSample{L"TZ01", 273.2});
      two.push_back(ZoneSample{L"TZ02", -40.0});
      p.Observe(two, 30.0);
    }
    check("implausible-dropped", p.Value() < 0, "a zone outside -20..125 is ignored");
  }
  return fails;
}
