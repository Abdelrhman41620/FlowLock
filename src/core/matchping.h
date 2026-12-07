#pragma once
#include <cstdint>
#include <string>

// The strip's ping, done honestly.
//
// The number on the scoreboard is measured inside the game, by the game, from
// its own netcode. It cannot be read from outside without touching the game's
// process, and that is exactly what an anti-cheat exists to stop. What can be
// done from outside is find the server the game is actually talking to and
// measure the wire to it, then label it as the server, never as the game's own
// number.
//
// A match is not one fixed server: it can sit on a different machine within a
// match and between matches. So nothing is pinned. Flows are ranked by sustained
// packet rate in both directions, and the winner of the last few seconds is the
// server; when the game moves, the winner changes on its own.
namespace matchping {

// Which process is the game. 0 means no game is known, and nothing is ranked.
void SetGamePid(uint32_t pid);

// One packet seen on the passive path: a lookup and two counters, nothing more.
void Observe(uint32_t pid, uint16_t localPort, uint16_t remotePort, uint32_t remoteIp, bool outbound,
             unsigned long long nowMs);

// Ages the window, picks the server and probes it. Call about once a second.
void Tick(unsigned long long nowMs);

uint32_t Endpoint();  // the server's address, 0 when no flow looks like a match
int EndpointPps();    // the rate it was chosen on, for the log and the self-test
double Rtt();         // round trip in ms to what answered, -1 when nothing did
// "match"  the server itself answered
// "gateway" the server is silent, the last hop before it answered
// "silent"  nothing answered at all
// "none"    no flow looks like a match
std::string State();
void Reset();

// The rule itself, separated so it can be tested without packets or a clock.
constexpr int kMinPps = 45;
constexpr int kWindow = 3;

// A flow is the match server when it belongs to the game process and carried at
// least kMinPps packets a second in both directions in each of the last kWindow
// seconds. Among those, the one with the highest sustained rate wins.
struct Flow {
  uint32_t pid = 0;
  uint32_t remoteIp = 0;
  uint16_t localPort = 0;
  uint16_t remotePort = 0;
  unsigned long long lastSeen = 0;
  int cOut = 0;  // packets this second, outbound
  int cIn = 0;   // packets this second, inbound
  int hOut[kWindow] = {0, 0, 0};
  int hIn[kWindow] = {0, 0, 0};
};

// Returns the address of the winning flow, or 0. `pps` gets its sustained rate.
uint32_t Pick(const Flow* flows, int n, uint32_t gamePid, int* pps);

}  // namespace matchping
