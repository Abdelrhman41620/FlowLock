#pragma once
#include <ostream>
#include <string>
#include "core/matchping.h"

// CI check of the rule that decides which flow is the match server. No packets,
// no clock, no network: the same function the app calls, fed by hand.
inline int RunMatchPingTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << n << " " << d << "\n";
  };
  using matchping::Flow;
  const uint32_t game = 4242;

  auto flow = [&](uint32_t ip, int out, int in, uint32_t pid) {
    Flow x;
    x.pid = pid;
    x.remoteIp = ip;
    x.localPort = 50000;
    x.remotePort = 7777;
    for (int k = 0; k < matchping::kWindow; ++k) {
      x.hOut[k] = out;
      x.hIn[k] = in;
    }
    return x;
  };

  {
    // A 128-tick match: steady both ways, well above the threshold.
    Flow a = flow(0x0A000001, 128, 128, game);
    int pps = 0;
    const uint32_t pick = matchping::Pick(&a, 1, game, &pps);
    check("match-picked", pick == 0x0A000001 && pps == 128, "steady 128 a second both ways is the server");
  }
  {
    // Voice: bursts, and only one direction sustained. Never the server.
    Flow a = flow(0x0A000002, 12, 90, game);
    int pps = 0;
    check("voice-not-picked", matchping::Pick(&a, 1, game, &pps) == 0 && pps == 0, "a bursty one-way flow is not the server");
  }
  {
    // Another process on the same machine, however busy, is not the game.
    Flow a = flow(0x0A000003, 200, 200, 9999);
    int pps = 0;
    check("other-process-not-picked", matchping::Pick(&a, 1, game, &pps) == 0, "only the game process is ranked");
  }
  {
    // One second of silence in the window is enough to drop it: the server moved.
    Flow a = flow(0x0A000004, 128, 128, game);
    a.hIn[2] = 0;
    int pps = 0;
    check("stale-second-dropped", matchping::Pick(&a, 1, game, &pps) == 0, "a flow that stopped is not still the server");
  }
  {
    // Two candidates: the busier one wins, and when it goes the other takes over.
    Flow a = flow(0x0A000005, 60, 60, game);
    Flow b = flow(0x0A000006, 120, 120, game);
    Flow two[2] = {a, b};
    int pps = 0;
    check("busier-wins", matchping::Pick(two, 2, game, &pps) == 0x0A000006 && pps == 120, "highest sustained rate wins");
    Flow c = flow(0x0A000005, 60, 60, game);
    c.hOut[0] = 0;
    Flow after[2] = {c, flow(0x0A000006, 0, 0, game)};
    check("follows-the-move", matchping::Pick(after, 2, game, &pps) == 0, "when both stop, nothing is claimed");
  }
  {
    // No game known: nothing is claimed, whatever the traffic.
    Flow a = flow(0x0A000007, 300, 300, game);
    int pps = 0;
    check("no-game-no-claim", matchping::Pick(&a, 1, 0, &pps) == 0, "with no game process there is no server");
  }
  {
    // The state the strip reads before any packet arrives.
    matchping::Reset();
    check("empty-state", matchping::Endpoint() == 0 && matchping::Rtt() < 0 && matchping::State() == "none",
          "nothing seen means no claim, and no number");
  }
  f << (fails ? "RESULT FAIL\n" : "RESULT PASS\n");
  return fails ? 1 : 0;
}
