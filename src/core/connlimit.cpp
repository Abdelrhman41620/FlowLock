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

const Rule* Match(const std::vector<Rule>& rules, const std::string& app, const Key& k) {
  for (const Rule& r : rules) {
    if (!r.enabled) continue;
    if (!r.app.empty() && r.app != app) continue;
    if (r.proto != 0 && r.proto != k.proto) continue;
    if (r.remotePort != 0 && r.remotePort != k.remotePort) continue;
    if (r.remoteV4 != 0 && r.remoteV4 != k.remote) continue;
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
