#pragma once
#include <atomic>
#include <cstdint>
#include <string>

// While the VPN tunnel is up, every byte an app sends is seen twice by a packet
// filter: once as the app's own packet on the tunnel adapter, and once more as
// the encrypted copy that goes to the relay. The second one belongs to the
// tunnel, not to the app. Counting it would double every number on screen and
// let a speed limit shape the same data twice.
//
// The relay's address is all that is needed to tell them apart: a packet to or
// from the relay is the tunnel's own, and passes untouched and uncounted.
namespace tunnelmask {

// Host byte order. 0 means no tunnel.
inline std::atomic<uint32_t> g_relay{0};

// Dotted IPv4 text to host order. 0 on anything that is not a plain IPv4 address.
inline uint32_t ParseV4(const std::string& s) {
  uint32_t out = 0;
  int parts = 0;
  size_t i = 0;
  while (i <= s.size()) {
    size_t j = i;
    unsigned v = 0;
    while (j < s.size() && s[j] >= '0' && s[j] <= '9') {
      v = v * 10 + (unsigned)(s[j] - '0');
      if (v > 255) return 0;
      j++;
    }
    if (j == i) return 0;
    out = (out << 8) | v;
    parts++;
    if (j == s.size()) break;
    if (s[j] != '.') return 0;
    i = j + 1;
  }
  return parts == 4 ? out : 0;
}

inline void Set(const std::string& ip) { g_relay.store(ParseV4(ip), std::memory_order_relaxed); }
inline void Clear() { g_relay.store(0, std::memory_order_relaxed); }

// True for a packet whose source or destination (host order) is the live relay.
inline bool IsOuter(uint32_t srcHost, uint32_t dstHost) {
  uint32_t r = g_relay.load(std::memory_order_relaxed);
  return r != 0 && (srcHost == r || dstHost == r);
}

}  // namespace tunnelmask
