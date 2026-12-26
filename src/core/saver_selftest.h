#pragma once
#include <string>

#include "core/choke.h"
#include "core/saver.h"

// --saver-selftest: the Save Mode decision, on a synthetic process table. It
// has to prove the two things that matter and cannot be proven by looking at a
// screenshot: that the processes which keep the machine alive are never held
// back, and that the program in front is exempt rather than guessed at.
//
// Everything here is qualified with saver:: on purpose. There is more than one
// Verdict in this codebase, and a using-directive in a header made the two
// collide the first time this was built.
inline bool RunSaverSelftest(std::string& report) {
  int checks = 0, bad = 0;
  auto want = [&](const char* what, saver::Facts f, saver::Verdict expect) {
    const saver::Verdict got = saver::Decide(f);
    checks++;
    if (got != expect) {
      bad++;
      report += std::string("FAIL ") + what + " expected " + std::to_string((int)expect) + " got " +
                std::to_string((int)got) + "\n";
    } else {
      report += std::string("ok   ") + what + "\n";
    }
  };

  saver::Facts plain;
  want("an ordinary app is held back", plain, saver::HeldBack);
  saver::Facts svc; svc.essential = true;
  want("svchost is never held back", svc, saver::CannotLimit);
  saver::Facts av; av.essential = true;
  want("a security product is never held back", av, saver::CannotLimit);
  saver::Facts ac; ac.companion = true;
  want("anti-cheat is never held back", ac, saver::CannotLimit);
  saver::Facts tun; tun.tunnel = true;
  want("the tunnel is never held back", tun, saver::CannotLimit);
  saver::Facts self; self.self = true;
  want("FlowLock is never held back", self, saver::CannotLimit);
  saver::Facts unk; unk.unidentified = true;
  want("an unreadable process is never held back", unk, saver::CannotLimit);
  saver::Facts win; win.pathUnderWindows = true;
  want("anything in Windows is never held back", win, saver::CannotLimit);
  saver::Facts nopath; nopath.pathEmpty = true;
  want("a process with no path is never held back", nopath, saver::CannotLimit);
  saver::Facts front; front.inFront = true;
  want("the window in front is exempt", front, saver::FullSpeed);
  saver::Facts keep; keep.keep = true;
  want("a kept app is exempt", keep, saver::FullSpeed);
  saver::Facts both; both.inFront = true; both.keep = true;
  want("exempt twice over is still exempt", both, saver::FullSpeed);
  // A kept app that is also a system process stays unlimitable: the keep list
  // can never make the machine limit svchost.
  saver::Facts keptSvc; keptSvc.essential = true; keptSvc.keep = true;
  want("the keep list cannot unlock a system process", keptSvc, saver::CannotLimit);

  // The three rates are three numbers, in order, and none of them is zero.
  const uint64_t slow = 64 * 1024;
  const uint64_t line = 100ull * 1024 * 1024;
  const uint64_t high = saver::LevelBytes(0, line, slow);
  const uint64_t normal = saver::LevelBytes(1, line, slow);
  const uint64_t medium = saver::LevelBytes(2, line, slow);
  auto expectRate = [&](const char* what, bool ok) {
    checks++;
    if (!ok) {
      bad++;
      report += std::string("FAIL ") + what + "\n";
    } else {
      report += std::string("ok   ") + what + "\n";
    }
  };
  expectRate("High is no limit of ours", high == 0);
  expectRate("Normal is a share of the line and above the slow rate", normal > slow && normal <= line / 2);
  expectRate("Medium sits between the slow rate and Normal", medium > slow && medium < normal);

  // Delivery Optimization: the prior state round-trips, including "it was not
  // set at all", which is the case that must delete the value rather than
  // write a zero over someone else's policy.
  saver::DoPrior p0;
  saver::DoPrior back0;
  expectRate("an absent prior value round-trips",
             saver::DecodeDoPrior(saver::EncodeDoPrior(p0), back0) && !back0.existed && back0.value == 0);
  saver::DoPrior p1; p1.existed = true; p1.value = 4294967295u;
  saver::DoPrior back1;
  expectRate("a set prior value round-trips exactly",
             saver::DecodeDoPrior(saver::EncodeDoPrior(p1), back1) && back1.existed && back1.value == p1.value);
  saver::DoPrior junk;
  expectRate("a malformed prior value is refused",
             !saver::DecodeDoPrior("v:12x", junk) && !saver::DecodeDoPrior("", junk));

  // Choke: the same table, a harder decision, and the one door in it. The floor
  // has to win over everything, and the grace window has to be spent once and
  // never extended - a flow that can keep extending it is the choke not working.
  auto wantChoke = [&](const char* what, saver::ChokeFacts f, saver::ChokeVerdict expect) {
    const saver::ChokeVerdict got = saver::ChokeDecide(f);
    checks++;
    if (got != expect) {
      bad++;
      report += std::string("FAIL ") + what + " expected " + std::to_string((int)expect) + " got " +
                std::to_string((int)got) + "\n";
    } else {
      report += std::string("ok   ") + what + "\n";
    }
  };
  saver::ChokeFacts c0;
  wantChoke("choke cuts an ordinary app", c0, saver::ChokeDeny);
  saver::ChokeFacts c1; c1.floor = true;
  wantChoke("choke never cuts the floor", c1, saver::ChokeAllow);
  saver::ChokeFacts c2; c2.inFront = true;
  wantChoke("choke lets the program in front through", c2, saver::ChokeAllow);
  saver::ChokeFacts c3; c3.visible = true;
  wantChoke("choke lets a program with a window through", c3, saver::ChokeAllow);
  saver::ChokeFacts c4; c4.keep = true;
  wantChoke("choke lets a program he added through", c4, saver::ChokeAllow);
  saver::ChokeFacts c5; c5.floor = true; c5.keep = false; c5.visible = false;
  wantChoke("the floor wins even with nothing else set", c5, saver::ChokeAllow);

  choke::Grace g(40, 64);
  choke::Key k{0x08080808u, 51000, 443, 6};
  expectRate("an unnamed flow is held inside its window", g.OnUnknown(k, 1000) == choke::Hold);
  expectRate("still held at the last millisecond", g.OnUnknown(k, 1039) == choke::Hold);
  expectRate("the window is spent once", g.OnUnknown(k, 1040) == choke::Send);
  expectRate("and never extended", g.OnUnknown(k, 1100) == choke::Send && g.OnUnknown(k, 60000) == choke::Send);
  expectRate("a spent window fails open exactly once", g.failedOpen() == 1 && g.held() == 1);
  choke::Key k2{0x01010101u, 51000, 443, 6};
  expectRate("a different far end on the same ports is a new flow", g.OnUnknown(k2, 2000) == choke::Hold);
  g.Resolved(k2);
  expectRate("a resolved flow ends its window at once", g.OnUnknown(k2, 2001) == choke::Send);
  choke::Key v6a{0, 0x1111ull, 52000, 443, 6, true};
  choke::Key v6b{0, 0x2222ull, 52000, 443, 6, true};
  choke::Grace g6(40, 64);
  expectRate("two IPv6 flows on the same ports are two flows", g6.OnUnknown(v6a, 1000) == choke::Hold);
  expectRate("and the second one gets its own window", g6.OnUnknown(v6b, 1000) == choke::Hold);
  choke::Key dirA{0x08080808u, 53000, 443, 6, true};
  choke::Key dirB{0x08080808u, 53000, 443, 6, false};
  expectRate("outbound and inbound are different flows", !(dirA == dirB));
  // A spent window has to survive the table being rebuilt, or a live flow that
  // never names itself would be handed a fresh one.
  choke::Grace rb(40, 8);
  choke::Key live{0x09090909u, 54000, 443, 6, true};
  rb.OnUnknown(live, 1000);
  rb.OnUnknown(live, 1040);  // spent, failed open
  for (int i = 0; i < 40; i++) {
    choke::Key kk{(uint32_t)(i + 1), (uint16_t)(3000 + i), 443, 6, true};
    rb.OnUnknown(kk, 1040 + i);
  }
  expectRate("a spent window is still spent after the table rebuilds", rb.OnUnknown(live, 1100) == choke::Send);
  // A table full of live flows makes room instead of refusing them, and it does
  // not walk the whole table once per packet.
  choke::Grace grow(40, 8);
  const size_t cap0 = grow.capacity();
  for (int i = 0; i < 40; i++) {
    choke::Key kk{(uint32_t)(i + 1), (uint16_t)(4000 + i), 443, 6, true};
    grow.OnUnknown(kk, 1000);
  }
  expectRate("a table of live flows grows instead of refusing them", grow.capacity() > cap0 && grow.failedOpen() == 0);
  // Past the largest table it will grow to, a flow is let through rather than
  // held forever: the door has a ceiling, and the page counts what went through
  // it.
  choke::Grace big(40, 1024);
  for (int i = 0; i < 70000; i++) {
    choke::Key kk{};
    kk.remote = (uint32_t)(i + 1);
    kk.lport = (uint16_t)(2000 + (i & 0x3FFF));
    kk.rport = 443;
    kk.proto = 6;
    big.OnUnknown(kk, 1000);  // all inside one millisecond: nothing can be swept
  }
  expectRate("past the largest table, a flow fails open instead of being held", big.failedOpen() > 0);
  expectRate("and the table stays inside its ceiling", big.size() <= big.capacity());

  report += bad == 0 ? "SAVER OK " : "SAVER FAILED ";
  report += std::to_string(checks) + " checks\n";
  return bad == 0;
}
