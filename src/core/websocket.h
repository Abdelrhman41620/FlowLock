#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

// The engine's feed for the web UI.
//
// A WebSocket bound to 127.0.0.1 on a port the OS picks, refusing any request
// that does not carry this run's token. The host pushes one frame a second; the
// UI never asks for anything, so there is no polling and no synchronous call
// from the page into the engine. Nothing is read back from the page either:
// this step only carries the engine's own numbers to the screen.
class WebSocketFeed {
 public:
  using Provider = std::function<std::string()>;

  WebSocketFeed() = default;
  ~WebSocketFeed();
  WebSocketFeed(const WebSocketFeed&) = delete;
  WebSocketFeed& operator=(const WebSocketFeed&) = delete;

  // Starts listening. `err` says why when it returns false.
  bool start(Provider provider, std::string* err);
  void stop();

  uint16_t port() const { return port_; }
  const std::string& token() const { return token_; }

 private:
  void run();

  Provider provider_;
  std::string token_;
  uint16_t port_ = 0;
  std::atomic<bool> stopping_{false};
  std::thread thread_;
};
