#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Per-connection limits: a rule that applies to one connection - one app talking
// to one remote address and port - instead of to the whole app. NetLimiter's
// connection list works this way: pick a connection, right-click, set a limit.
//
// No Windows calls here, so CI drives it with synthetic packets
// (--conn-selftest) and proves the matching order and the rate.
namespace connlimit {

struct Rule {
  std::string app;         // lowercase exe name, "" = any app
  uint32_t remoteV4 = 0;   // host order, 0 = any address
  uint8_t prefixBits = 0;  // 0 = any address; 32 = this exact one; 16 = the whole /16
  uint16_t remotePort = 0; // 0 = any port
  uint16_t localPort = 0;  // 0 = any port
  uint8_t proto = 0;       // 6 TCP, 17 UDP, 0 = any
  uint64_t downBps = 0;    // 0 = no limit
  uint64_t upBps = 0;
  bool block = false;
  bool enabled = true;
};

// One connection, as the engine sees it on the packet path.
struct Key {
  uint32_t remote = 0;
  uint16_t remotePort = 0;
  uint16_t localPort = 0;
  uint8_t proto = 0;
  bool operator<(const Key& o) const {
    if (remote != o.remote) return remote < o.remote;
    if (remotePort != o.remotePort) return remotePort < o.remotePort;
    if (localPort != o.localPort) return localPort < o.localPort;
    return proto < o.proto;
  }
};

// True when `addr` is inside the rule's address range. A rule with no address
// set matches everything.
bool InRange(const Rule& r, uint32_t addr);

// Dotted text plus a prefix length, as a filter is written: "192.168.0.0/16".
// Returns false on text that is not an address or a prefix out of range.
bool ParseCidr(const std::string& text, uint32_t& addr, uint8_t& bits);

// Dotted IPv4 text to host order. 0 on anything else, so "any" and a bad value
// are the same thing here; the caller validates the text when it saves it.
uint32_t ParseV4(const std::string& s);
// Host order back to dotted text ("0.0.0.0" for 0, which the caller reads as any).
std::string ToText(uint32_t v);

// The first rule that matches. Rules are tried in the order the user sees them,
// so a specific rule placed above a general one wins.
const Rule* Match(const std::vector<Rule>& rules, const std::string& app, const Key& k);

// Token buckets, one per connection and direction. A connection that is over
// its limit has its packets dropped, which is what makes TCP back off; nothing
// is held, because a held packet is latency the user feels.
class Buckets {
 public:
  // True when this packet must be dropped.
  bool over(const Key& k, uint64_t rateBps, unsigned len, bool outbound, double nowSec);
  void forget(const Key& k);
  size_t size() const { return b_.size(); }
  // Drop buckets that have been idle for a while, so a long session does not
  // grow one entry per connection forever.
  void prune(double nowSec, double idleSec);

 private:
  struct B {
    double tokens[2] = {0, 0};  // 0 down, 1 up
    double last = 0;
  };
  std::map<Key, B> b_;
};

}  // namespace connlimit
