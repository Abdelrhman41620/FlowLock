#pragma once
#include <atomic>

// Measures the line itself: a few seconds of download and a few seconds of
// upload against Cloudflare's public speed endpoints, over HTTPS, from several
// connections at once (one connection alone underreports a fast line).
//
// The result is a floor, not a verdict: other apps using the line at the same
// moment make it read low, so the engine keeps the larger of this and what it
// has seen on its own.
namespace linebw {

struct Result {
  bool ok = false;
  double downBps = 0;  // bytes per second
  double upBps = 0;
};

// Blocks for about 2 x seconds. Safe to call from a worker thread.
// keepGoing: when it turns false the run stops early (the app is quitting).
Result Measure(int seconds = 6, const std::atomic<bool>* keepGoing = nullptr);

}  // namespace linebw
