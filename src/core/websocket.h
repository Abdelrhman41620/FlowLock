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
  // How many clients the feed is serving right now. The host writes it to the
  // log when it changes: "the page says it is not connected" and "the page never
  // opened the feed" look identical on screen, and this is the difference.
  int clients() const { return clients_.load(); }

 private:
  void run();

  Provider provider_;
  std::string token_;
  uint16_t port_ = 0;
  std::atomic<bool> stopping_{false};
  std::atomic<int> clients_{0};
  std::thread thread_;
};
