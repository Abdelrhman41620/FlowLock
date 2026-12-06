#pragma once
#include <ostream>
#include <string>
#include "core/ipc.h"

// CI check of the pipe framing: a frame round-trips, a frame split across reads
// reassembles, two frames in one read both come out in order, and a length that
// cannot be believed stops the stream instead of guessing.
inline int RunIpcTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << n << " " << d << "\n";
  };

  std::string frame = ipc::Encode(ipc::Type::Request, "{\"cmd\":\"status\"}");
  check("frame-length", frame.size() == 5 + std::string("{\"cmd\":\"status\"}").size(),
        "5 bytes of header plus the body");
  check("frame-type", (uint8_t)frame[4] == (uint8_t)ipc::Type::Request, "type byte");

  {
    ipc::Parser p;
    p.feed(frame.data(), frame.size());
    ipc::Type t{};
    std::string body;
    check("round-trip", p.next(t, body) && t == ipc::Type::Request && body == "{\"cmd\":\"status\"}",
          "one frame in, one frame out");
    check("round-trip-empty", !p.next(t, body) && p.pending() == 0, "nothing left over");
  }
  {
    ipc::Parser p;
    ipc::Type t{};
    std::string body;
    bool anyEarly = false;
    for (size_t i = 0; i < frame.size(); i++) {
      p.feed(&frame[i], 1);
      if (p.next(t, body)) anyEarly = anyEarly || i + 1 < frame.size();
    }
    check("split-read", t == ipc::Type::Request && body == "{\"cmd\":\"status\"}" && !anyEarly,
          "one byte at a time, no frame before the last byte");
  }
  {
    ipc::Parser p;
    std::string two = ipc::Encode(ipc::Type::Request, "a") + ipc::Encode(ipc::Type::Reply, "b");
    p.feed(two.data(), two.size());
    ipc::Type t1{}, t2{};
    std::string b1, b2;
    bool ok = p.next(t1, b1) && p.next(t2, b2);
    check("two-in-one-read", ok && b1 == "a" && b2 == "b" && t1 == ipc::Type::Request && t2 == ipc::Type::Reply,
          "in order");
  }
  {
    ipc::Parser p;
    std::string junk = std::string("\xff\xff\xff\x7f\x01", 5);  // 2 GB long: cannot be believed
    p.feed(junk.data(), junk.size());
    ipc::Type t{};
    std::string body;
    check("absurd-length-rejected", !p.next(t, body) && p.bad(), p.error());
  }
  {
    ipc::Parser p;
    std::string zero("\x00\x00\x00\x00\x01", 5);  // a frame with no body at all
    p.feed(zero.data(), zero.size());
    ipc::Type t{};
    std::string body;
    check("empty-frame-rejected", !p.next(t, body) && p.bad(), p.error());
  }
  {
    ipc::Parser p;
    std::string weird = ipc::Encode(ipc::Type::Reply, "x");
    weird[4] = (char)9;  // a type neither side knows
    p.feed(weird.data(), weird.size());
    ipc::Type t{};
    std::string body;
    check("unknown-type-rejected", !p.next(t, body) && p.bad(), p.error());
  }
  {
    ipc::Parser p;
    std::string big(ipc::kMaxFrame - 1, 'x');  // the largest body a frame may carry
    std::string f2 = ipc::Encode(ipc::Type::Reply, big);
    p.feed(f2.data(), f2.size());
    ipc::Type t{};
    std::string body;
    check("largest-frame-ok", p.next(t, body) && body.size() == big.size(), "a full megabyte frame");
  }
  return fails ? 1 : 0;
}
