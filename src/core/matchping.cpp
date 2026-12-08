#include "core/matchping.h"

#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <vector>

namespace matchping {
namespace {

std::mutex g_m;
uint32_t g_gamePid = 0;
std::map<uint64_t, Flow> g_flows;
uint32_t g_endpoint = 0;
int g_pps = 0;
double g_rtt = -1;
std::string g_state = "none";
// What the last probe actually measured: the server, or the last hop before a
// silent one. Kept with the time it was learned so it is not re-resolved every
// second.
uint32_t g_probeIp = 0;
unsigned long long g_probeIpAt = 0;
unsigned long long g_lastTick = 0;

uint64_t Key(const Flow& f) {
  return ((uint64_t)f.localPort << 48) | ((uint64_t)f.remotePort << 32) | f.remoteIp;
}

}  // namespace

uint32_t Pick(const Flow* flows, int n, uint32_t gamePid, int* pps) {
  uint32_t best = 0;
  int bestRate = 0;
  // No game, no claim. Without this a busy flow from any program would be
  // reported as "the server", which is a number under a game's name that has
  // nothing to do with the game.
  if (gamePid == 0) {
    if (pps) *pps = 0;
    return 0;
  }
  for (int i = 0; i < n; ++i) {
    const Flow& f = flows[i];
    if (f.remoteIp == 0) continue;
    if (gamePid != 0 && f.pid != gamePid) continue;
    int minOut = f.hOut[0], minIn = f.hIn[0];
    for (int k = 1; k < kWindow; ++k) {
      minOut = std::min(minOut, f.hOut[k]);
      minIn = std::min(minIn, f.hIn[k]);
    }
    if (minOut < kMinPps || minIn < kMinPps) continue;
    const int rate = std::min(minOut, minIn);
    if (rate > bestRate) {
      bestRate = rate;
      best = f.remoteIp;
    }
  }
  if (pps) *pps = bestRate;
  return best;
}

void SetGamePid(uint32_t pid) {
  std::lock_guard<std::mutex> lk(g_m);
  g_gamePid = pid;
}

void Observe(uint32_t pid, uint16_t localPort, uint16_t remotePort, uint32_t remoteIp, bool outbound,
             unsigned long long nowMs) {
  if (remoteIp == 0) return;
  std::lock_guard<std::mutex> lk(g_m);
  if (g_gamePid == 0 || pid != g_gamePid) return;
  Flow f;
  f.localPort = localPort;
  f.remotePort = remotePort;
  f.remoteIp = remoteIp;
  auto it = g_flows.find(Key(f));
  if (it == g_flows.end()) {
    f.pid = pid;
    f.lastSeen = nowMs;
    (outbound ? f.cOut : f.cIn) = 1;
    it = g_flows.emplace(Key(f), f).first;
  } else {
    (outbound ? it->second.cOut : it->second.cIn)++;
    it->second.lastSeen = nowMs;
  }
}

namespace {

// One ICMP echo, with the hop count this TTL allows. `ttl` 0 means the default.
// Returns the round trip in ms, or -1 when nothing answered, and fills `from`
// with whoever answered: the server itself, or a router in front of it.
double Echo(HANDLE icmp, uint32_t ip, unsigned char ttl, unsigned* status, uint32_t* from) {
  char payload[32] = "FlowLockMatchPing0123456789ab";
  char reply[sizeof(ICMP_ECHO_REPLY) + 128];
  IP_OPTION_INFORMATION opts{};
  opts.Ttl = ttl;
  const DWORD n = IcmpSendEcho2(icmp, nullptr, nullptr, nullptr, ip, payload, sizeof(payload),
                                ttl ? &opts : nullptr, reply, sizeof(reply), 400);
  if (n == 0) {
    if (status) *status = 0;
    return -1;
  }
  const ICMP_ECHO_REPLY* r = (const ICMP_ECHO_REPLY*)reply;
  if (status) *status = r->Status;
  if (from) *from = r->Address;
  if (r->Status != IP_SUCCESS && r->Status != IP_TTL_EXPIRED_TRANSIT) return -1;
  return (double)r->RoundTripTime;
}

}  // namespace

void Tick(unsigned long long nowMs) {
  std::vector<Flow> snapshot;
  uint32_t gamePid = 0;
  {
    std::lock_guard<std::mutex> lk(g_m);
    gamePid = g_gamePid;
    // Close the second that just ended: its counts become the newest bucket and
    // a new second starts from zero.
    for (auto it = g_flows.begin(); it != g_flows.end();) {
      Flow& f = it->second;
      for (int k = kWindow - 1; k > 0; --k) {
        f.hOut[k] = f.hOut[k - 1];
        f.hIn[k] = f.hIn[k - 1];
      }
      f.hOut[0] = f.cOut;
      f.hIn[0] = f.cIn;
      f.cOut = 0;
      f.cIn = 0;
      if (nowMs > f.lastSeen + 5000) {
        it = g_flows.erase(it);
      } else {
        ++it;
      }
    }
    for (auto& kv : g_flows) snapshot.push_back(kv.second);
  }
  int pps = 0;
  const uint32_t ep = gamePid ? Pick(snapshot.data(), (int)snapshot.size(), gamePid, &pps) : 0;

  double rtt = -1;
  std::string state = "none";
  uint32_t probeIp = 0;
  if (ep != 0) {
    // The probe goes to the server itself; when it stays silent, to the last hop
    // in front of it, which answers and sits a millisecond or two away. What was
    // learned is kept for a minute so the escalation is not run every second.
    if (g_endpoint == ep && g_probeIp != 0 && nowMs < g_probeIpAt + 60000) {
      probeIp = g_probeIp;
    } else {
      probeIp = ep;
    }
    static HANDLE icmp = IcmpCreateFile();
    if (icmp != INVALID_HANDLE_VALUE) {
      unsigned status = 0;
      uint32_t from = 0;
      rtt = Echo(icmp, probeIp, 0, &status, &from);
      if (rtt >= 0) {
        state = (probeIp == ep) ? "match" : "gateway";
      } else if (probeIp == ep) {
        // The server stays silent, which Riot's own machines often do. Walk out
        // one hop at a time and keep the last router that answers: it sits a
        // millisecond or two in front of the server, and it does answer.
        for (unsigned char ttl = 1; ttl <= 12; ++ttl) {
          unsigned st = 0;
          uint32_t hopFrom = 0;
          const double r = Echo(icmp, ep, ttl, &st, &hopFrom);
          if (r < 0) continue;
          if (st == IP_SUCCESS) {
            rtt = r;
            probeIp = ep;
            state = "match";
            break;
          }
          rtt = r;
          probeIp = hopFrom ? hopFrom : ep;
          state = "gateway";
        }
      }
    }
    if (rtt >= 0 && state == "none") state = (probeIp == ep) ? "match" : "gateway";
    if (rtt < 0) state = "silent";
  }

  std::lock_guard<std::mutex> lk(g_m);
  g_endpoint = ep;
  g_pps = pps;
  g_rtt = rtt;
  g_state = state;
  if (ep != 0) {
    g_probeIp = probeIp;
    g_probeIpAt = nowMs;
  } else {
    g_probeIp = 0;
  }
  g_lastTick = nowMs;
}

uint32_t Endpoint() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_endpoint;
}
int EndpointPps() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_pps;
}
double Rtt() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_rtt;
}
std::string State() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_state;
}
void Reset() {
  std::lock_guard<std::mutex> lk(g_m);
  g_flows.clear();
  g_endpoint = 0;
  g_pps = 0;
  g_rtt = -1;
  g_state = "none";
  g_probeIp = 0;
  g_probeIpAt = 0;
  g_lastTick = 0;
}

}  // namespace matchping
