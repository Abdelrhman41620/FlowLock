#pragma once
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

// The one door in Choke, and how narrow it is.
//
// A packet arrives before the socket layer has told us which program opened the
// connection. Under Soft that costs one slow packet; under Choke it would cost
// the handshake, and the program would never connect at all. So an unattributed
// flow gets one short window: its own first packets are held just long enough
// for the socket event to land. The window is spent once and never extended -
// a flow that can keep extending it is not a grace window, it is the choke not
// working.
//
// Pure on purpose: a fake clock puts it through every path in the self-test,
// and the shipped engine runs this same code.
namespace choke {

struct Key {
  uint32_t remote = 0;    // the far IPv4 address, so a reused local port is a new flow
  uint64_t remote6 = 0;   // the far IPv6 address, folded; 0 for IPv4
  uint16_t lport = 0;
  uint16_t rport = 0;
  uint8_t proto = 0;
  bool outbound = false;  // the two directions are different flows

  bool operator==(const Key& o) const {
    return remote == o.remote && remote6 == o.remote6 && lport == o.lport && rport == o.rport &&
           proto == o.proto && outbound == o.outbound;
  }
};

inline uint64_t Hash(const Key& k) {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&h](uint64_t v) {
    h ^= v;
    h *= 1099511628211ull;
  };
  mix(k.remote);
  mix(k.remote6);
  mix(((uint64_t)k.lport << 16) | k.rport);
  mix(((uint64_t)k.proto << 1) | (k.outbound ? 1u : 0u));
  return h;
}

// What to do with a packet whose flow has no owner yet.
enum Action {
  Hold = 0,  // keep it for the window: the socket event may still name the program
  Send = 1,  // let it go: the window is spent or the table is full
};

class Grace {
 public:
  explicit Grace(uint64_t windowMs = 40, size_t cap = 4096)
      : window_(windowMs), cap_(RoundUpPow2(cap)), tab_(cap_) {}

  // The table indexes with a mask, so its size is a power of two whatever the
  // caller asked for.
  static size_t RoundUpPow2(size_t n) {
    size_t p = 8;
    while (p < n && p < (size_t)1 << 20) p <<= 1;
    return p;
  }

  // The first packets of a flow we cannot attribute. Hold inside the window,
  // Send once it is spent - and only ever one window per flow.
  Action OnUnknown(const Key& k, uint64_t nowMs) {
    // The receive path and the pump that drains held packets both call this, so
    // the table is locked. It is held for a hash probe, not for a send.
    std::lock_guard<std::mutex> lk(m_);
    Slot* s = Find(k);
    if (!s) {
      if (used_ + 1 > cap_ - cap_ / 4) {
        // Below the ceiling, making room is the only thing worth doing: a
        // rebuild of a table full of young flows evicts nothing and costs a
        // full walk, which on the packet path is how a choke turns into packet
        // loss. Doubling keeps that walk rare. At the ceiling there is nothing
        // to grow into, so old entries are swept - once a second at most - and
        // past that a flow is let through and counted rather than held.
        if (cap_ < kMaxCap) {
          Grow();
        } else if (nowMs - lastRebuild_ >= 1000) {
          Rebuild(nowMs);
          lastRebuild_ = nowMs;
        }
        s = Find(k);
      }
      if (!s) {
        if (used_ >= cap_) {
          // No room to hold anything: fail open rather than drop a packet we
          // cannot judge. The page counts these.
          failedOpen_++;
          return Send;
        }
        s = Insert(k, nowMs + window_);
        held_++;
        return Hold;
      }
    }
    if (s->spent) return Send;
    if (nowMs < s->deadline) return Hold;
    s->spent = true;
    failedOpen_++;
    return Send;
  }

  // A new run of the mode starts its own count: the page's line is about what
  // happened while this mode is on, not since the app started.
  void ResetCounters() {
    std::lock_guard<std::mutex> lk(m_);
    held_ = 0;
    failedOpen_ = 0;
  }

  // The socket event landed: the flow has an owner, so its window is over.
  void Resolved(const Key& k) {
    std::lock_guard<std::mutex> lk(m_);
    Slot* s = Find(k);
    if (s) s->spent = true;
  }

  size_t held() const {
    std::lock_guard<std::mutex> lk(m_);
    return held_;
  }
  size_t failedOpen() const {
    std::lock_guard<std::mutex> lk(m_);
    return failedOpen_;
  }
  size_t size() const {
    std::lock_guard<std::mutex> lk(m_);
    return used_;
  }
  uint64_t window() const { return window_; }
  size_t capacity() const {
    std::lock_guard<std::mutex> lk(m_);
    return cap_;
  }

 private:
  struct Slot {
    Key k;
    uint64_t deadline = 0;
    bool used = false;
    bool spent = false;
  };

  Slot* Find(const Key& k) {
    size_t i = (size_t)(Hash(k) & (cap_ - 1));
    for (size_t n = 0; n < cap_; n++) {
      Slot& s = tab_[i];
      if (!s.used) return nullptr;
      if (s.k == k) return &s;
      i = (i + 1) & (cap_ - 1);
    }
    return nullptr;
  }

  Slot* Insert(const Key& k, uint64_t deadline) {
    size_t i = (size_t)(Hash(k) & (cap_ - 1));
    for (size_t n = 0; n < cap_; n++) {
      Slot& s = tab_[i];
      if (!s.used) {
        s.used = true;
        s.k = k;
        s.deadline = deadline;
        s.spent = false;
        used_++;
        return &s;
      }
      i = (i + 1) & (cap_ - 1);
    }
    return nullptr;
  }

  // Old entries go before the table fills: a flow from a minute ago is not
  // going to be asked about again, and a spent entry would otherwise rob a
  // later flow that reused the same ports of its own window.
  // Doubling keeps the mask valid and the probe cost flat while the flow count
  // climbs, which is what a busy machine does.
  void Grow() {
    if (cap_ >= kMaxCap) return;
    size_t next = cap_ * 2;
    if (next > kMaxCap) next = kMaxCap;
    std::vector<Slot> old;
    old.swap(tab_);
    const size_t oldCap = cap_;
    cap_ = next;
    tab_.assign(cap_, Slot{});
    used_ = 0;
    for (size_t i = 0; i < oldCap; i++) {
      Slot& s = old[i];
      if (!s.used) continue;
      Slot* n = Insert(s.k, s.deadline);
      if (n) n->spent = s.spent;
    }
  }

  void Rebuild(uint64_t nowMs) {
    // An unspent entry is old news after a minute. A spent one is kept for ten,
    // because forgetting that a flow already used its window is exactly how a
    // flow gets a second one.
    const uint64_t keepAfter = nowMs > 60000 ? nowMs - 60000 : 0;
    const uint64_t keepSpentAfter = nowMs > 600000 ? nowMs - 600000 : 0;
    std::vector<Slot> old;
    old.swap(tab_);
    tab_.assign(cap_, Slot{});
    used_ = 0;
    for (auto& s : old) {
      if (!s.used) continue;
      if (s.spent ? (s.deadline < keepSpentAfter) : (s.deadline < keepAfter)) continue;
      Insert(s.k, s.deadline);
      Slot* n = Find(s.k);
      if (n) n->spent = s.spent;
    }
  }

  static constexpr size_t kMaxCap = 1u << 16;
  mutable std::mutex m_;
  uint64_t window_;
  size_t cap_;
  uint64_t lastRebuild_ = 0;
  std::vector<Slot> tab_;
  size_t used_ = 0;
  size_t held_ = 0;
  size_t failedOpen_ = 0;
};

}  // namespace choke
