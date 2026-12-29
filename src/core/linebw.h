#pragma once
#include <atomic>
#include <string>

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
// host: the endpoint to measure against; empty means Cloudflare's own.
// phase, when given: 1 while the download runs, 2 while the upload runs.
// liveDown / liveUp, when given: the rate measured so far, updated a few times
// a second while each half of the run is going. The page's needle reads these,
// so the dial moves with the measurement instead of waiting for the result.
Result Measure(int seconds = 6, const std::atomic<bool>* keepGoing = nullptr,
               const std::string& host = std::string(), std::atomic<int>* phase = nullptr,
               std::atomic<double>* liveDown = nullptr, std::atomic<double>* liveUp = nullptr);

}  // namespace linebw
