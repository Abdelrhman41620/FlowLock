#pragma once
#include <cstdint>
#include <string>

// Save Mode: everything that can be limited is held to one low rate, except the
// program the user is working in. The exclusions here are the same ones the
// rest of the app already refuses to touch - a limiter that can hold back
// svchost can take the machine's networking with it, and that is the one thing
// this mode must never do.
//
// This header is deliberately free of Windows and of the engine: the decision is
// pure, so the self-test can put a synthetic process table through it and the
// shipped code runs the same function.
namespace saver {

enum Verdict {
  Untouched = 0,    // Save Mode is off, or nothing applies
  HeldBack = 1,     // limited to the slow rate
  FullSpeed = 2,    // the program in front, or one he put on the keep list
  CannotLimit = 3,  // a system, security, tunnel or unidentifiable process
};

// What the engine knows about one process, handed in rather than looked up.
struct Facts {
  bool essential = false;      // Windows core, shell, networking, security product
  bool companion = false;      // anti-cheat and platform session (Vanguard, Riot)
  bool tunnel = false;         // a VPN or the voice fix: its tunnel is not an app
  bool self = false;           // FlowLock itself
  bool unidentified = false;   // a protected process whose name could not be read
  bool inFront = false;        // the window the user is working in
  bool keep = false;           // on his keep list
  bool pathEmpty = false;      // the image path could not be read at all
  bool pathUnderWindows = false;  // the Windows folder or Microsoft's ProgramData
};

inline Verdict Decide(const Facts& f) {
  if (f.essential || f.companion || f.tunnel || f.self || f.unidentified) return CannotLimit;
  if (f.pathEmpty || f.pathUnderWindows) return CannotLimit;
  if (f.inFront || f.keep) return FullSpeed;
  return HeldBack;
}

// The two modes on the Save Mode page. Soft is the one that was built first:
// everything that can be limited runs at the slow rate and the program in front
// is exempt. Choke is the hard one: everything that is not exempt gets nothing
// at all. They are separate decisions rather than a number on a slider, because
// "slow" and "cut off" are not points on the same line.
enum Mode {
  Soft = 0,
  Choke = 1,
};

// Choke's verdict for one process. The floor is not a preference: a choke that
// can take out the resolver, DHCP, the security products or the tunnel leaves a
// machine that cannot reach anything, which is the one thing this mode must
// never do.
enum ChokeVerdict {
  ChokeAllow = 0,  // the floor, the program in front, an open window, or his list
  ChokeDeny = 1,   // everything else gets nothing
};

struct ChokeFacts {
  bool floor = false;    // system, security, tunnel, FlowLock, an unreadable path
  bool inFront = false;  // the window he is working in
  bool visible = false;  // it has a visible top-level window right now
  bool keep = false;     // on his own list
};

inline ChokeVerdict ChokeDecide(const ChokeFacts& f) {
  if (f.floor || f.inFront || f.visible || f.keep) return ChokeAllow;
  return ChokeDeny;
}

// The rate an exempt program gets. High is what the line gives, Normal is a
// share of it, Medium is below that but still well above the slow rate, so the
// three words mean three numbers on the page rather than three labels.
inline uint64_t LevelBytes(int level, uint64_t lineDown, uint64_t slow) {
  if (level <= 0) return 0;  // High: no limit of our own
  const uint64_t line = lineDown ? lineDown : slow * 8;
  const uint64_t share = level == 1 ? line / 2 : line / 4;
  return share > slow ? share : slow * 2;
}

// Delivery Optimization: the exact state the value had before Save Mode wrote
// it, so stopping puts back what was there instead of deleting something the
// app never created.
struct DoPrior {
  bool existed = false;
  uint32_t value = 0;
};

inline std::string EncodeDoPrior(const DoPrior& p) {
  if (!p.existed) return "absent";
  return "v:" + std::to_string((unsigned long long)p.value);
}

inline bool DecodeDoPrior(const std::string& s, DoPrior& out) {
  out = DoPrior{};
  if (s == "absent") return true;
  if (s.size() > 2 && s[0] == 'v' && s[1] == ':') {
    unsigned long long v = 0;
    for (size_t i = 2; i < s.size(); i++) {
      if (s[i] < '0' || s[i] > '9') return false;
      v = v * 10ull + (unsigned long long)(s[i] - '0');
      if (v > 0xFFFFFFFFull) return false;
    }
    out.existed = true;
    out.value = (uint32_t)v;
    return true;
  }
  return false;
}

}  // namespace saver
