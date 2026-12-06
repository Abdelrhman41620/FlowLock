#include "core/connlimit.h"

#include <algorithm>

namespace connlimit {

uint32_t ParseV4(const std::string& s) {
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

std::string ToText(uint32_t v) {
  return std::to_string((v >> 24) & 255) + "." + std::to_string((v >> 16) & 255) + "." +
         std::to_string((v >> 8) & 255) + "." + std::to_string(v & 255);
}

bool InRange(const Rule& r, uint32_t addr) {
  if (r.remoteV4 == 0 && r.prefixBits == 0) return true;  // any
  uint8_t bits = r.prefixBits > 32 ? 32 : r.prefixBits;
  if (bits == 0) return true;
  uint32_t mask = bits == 32 ? 0xffffffffu : (0xffffffffu << (32 - bits));
  return (addr & mask) == (r.remoteV4 & mask);
}

bool ParseCidr(const std::string& text, uint32_t& addr, uint8_t& bits) {
  std::string ip = text;
  bits = 32;
  size_t slash = text.find('/');
  if (slash != std::string::npos) {
    ip = text.substr(0, slash);
    std::string b = text.substr(slash + 1);
    if (b.empty() || b.size() > 2) return false;
    int v = 0;
    for (char c : b) {
      if (c < '0' || c > '9') return false;
      v = v * 10 + (c - '0');
    }
    if (v > 32) return false;
    bits = (uint8_t)v;
  }
  addr = ParseV4(ip);
  return addr != 0 || ip == "0.0.0.0";
}

const Rule* Match(const std::vector<Rule>& rules, const std::string& app, const Key& k) {
  for (const Rule& r : rules) {
    if (!r.enabled) continue;
    if (!r.app.empty() && r.app != app) continue;
    if (r.proto != 0 && r.proto != k.proto) continue;
    if (r.remotePort != 0 && r.remotePort != k.remotePort) continue;
    if (r.localPort != 0 && r.localPort != k.localPort) continue;
    if (!InRange(r, k.remote)) continue;
    return &r;
  }
  return nullptr;
}

bool Buckets::over(const Key& k, uint64_t rate, unsigned len, bool outbound, double now) {
  if (rate == 0) return false;
  auto it = b_.find(k);
  if (it == b_.end()) {
    B b;
    // A small start, not a full bucket: a new connection must not get a free
    // burst of a whole second's worth of data at a low limit.
    b.tokens[0] = b.tokens[1] = (double)rate * 0.05;
    b.last = now;
    it = b_.emplace(k, b).first;
  }
  B& b = it->second;
  double dt = std::max(0.0, now - b.last);
  b.last = now;
  double cap = (double)rate * 0.05;  // at most 50 ms of credit, so bursts stay small
  for (int d = 0; d < 2; d++) b.tokens[d] = std::min(cap, b.tokens[d] + dt * (double)rate);
  int d = outbound ? 1 : 0;
  if (b.tokens[d] >= (double)len) {
    b.tokens[d] -= (double)len;
    return false;
  }
  return true;
}

void Buckets::forget(const Key& k) { b_.erase(k); }

void Buckets::prune(double now, double idleSec) {
  for (auto it = b_.begin(); it != b_.end();) {
    if (now - it->second.last > idleSec)
      it = b_.erase(it);
    else
      ++it;
  }
}

}  // namespace connlimit
