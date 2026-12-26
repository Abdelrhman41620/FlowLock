#pragma once
#include <string>

#include "core/saver.h"

// --saver-selftest: the Save Mode decision, on a synthetic process table. It
// has to prove the two things that matter and cannot be proven by looking at a
// screenshot: that the processes which keep the machine alive are never held
// back, and that the program in front is exempt rather than guessed at.
inline bool RunSaverSelftest(std::string& report) {
  using namespace saver;
  int checks = 0, bad = 0;
  auto want = [&](const char* what, Facts f, Verdict expect) {
    const Verdict got = Decide(f);
    checks++;
    if (got != expect) {
      bad++;
      report += std::string("FAIL ") + what + " expected " + std::to_string((int)expect) + " got " +
                std::to_string((int)got) + "\n";
    } else {
      report += std::string("ok   ") + what + "\n";
    }
  };

  Facts plain;                        want("an ordinary app is held back", plain, HeldBack);
  Facts svc; svc.essential = true;    want("svchost is never held back", svc, CannotLimit);
  Facts av; av.essential = true;      want("a security product is never held back", av, CannotLimit);
  Facts ac; ac.companion = true;      want("anti-cheat is never held back", ac, CannotLimit);
  Facts tun; tun.tunnel = true;       want("the tunnel is never held back", tun, CannotLimit);
  Facts self; self.self = true;       want("FlowLock is never held back", self, CannotLimit);
  Facts unk; unk.unidentified = true; want("an unreadable process is never held back", unk, CannotLimit);
  Facts win; win.pathUnderWindows = true; want("anything in Windows is never held back", win, CannotLimit);
  Facts nopath; nopath.pathEmpty = true;  want("a process with no path is never held back", nopath, CannotLimit);
  Facts front; front.inFront = true;  want("the window in front is exempt", front, FullSpeed);
  Facts keep; keep.keep = true;       want("a kept app is exempt", keep, FullSpeed);
  Facts both; both.inFront = true; both.keep = true; want("exempt twice over is still exempt", both, FullSpeed);
  // A kept app that is also a system process stays unlimitable: the keep list
  // can never make the machine limit svchost.
  Facts keptSvc; keptSvc.essential = true; keptSvc.keep = true;
  want("the keep list cannot unlock a system process", keptSvc, CannotLimit);

  // The three rates are three numbers, in order, and none of them is zero.
  const uint64_t slow = 64 * 1024;
  const uint64_t line = 100ull * 1024 * 1024;
  const uint64_t high = LevelBytes(0, line, slow);
  const uint64_t normal = LevelBytes(1, line, slow);
  const uint64_t medium = LevelBytes(2, line, slow);
  auto expectRate = [&](const char* what, bool ok) {
    checks++;
    if (!ok) { bad++; report += std::string("FAIL ") + what + "\n"; }
    else report += std::string("ok   ") + what + "\n";
  };
  expectRate("High is no limit of ours", high == 0);
  expectRate("Normal is a share of the line and above the slow rate", normal > slow && normal <= line / 2);
  expectRate("Medium sits between the slow rate and Normal", medium > slow && medium < normal);

  // Delivery Optimization: the prior state round-trips, including "it was not
  // set at all", which is the case that must delete the value rather than
  // write a zero over someone else's policy.
  DoPrior p0; p0.existed = false;
  DoPrior back0;
  expectRate("an absent prior value round-trips",
             DecodeDoPrior(EncodeDoPrior(p0), back0) && !back0.existed && back0.value == 0);
  DoPrior p1; p1.existed = true; p1.value = 4294967295u;
  DoPrior back1;
  expectRate("a set prior value round-trips exactly",
             DecodeDoPrior(EncodeDoPrior(p1), back1) && back1.existed && back1.value == p1.value);
  DoPrior junk;
  expectRate("a malformed prior value is refused", !DecodeDoPrior("v:12x", junk) && !DecodeDoPrior("", junk));

  report += bad == 0 ? "SAVER OK " : "SAVER FAILED ";
  report += std::to_string(checks) + " checks\n";
  return bad == 0;
}
