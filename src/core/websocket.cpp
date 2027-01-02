#include "core/websocket.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <random>
#include <vector>

#include "core/wsproto.h"

#pragma comment(lib, "ws2_32.lib")

namespace {

std::string RandomToken() {
  std::random_device rd;
  static const char* hex = "0123456789abcdef";
  std::string out;
  out.reserve(32);
  for (int i = 0; i < 32; ++i) out.push_back(hex[rd() & 0xF]);
  return out;
}

bool SendAll(SOCKET s, const std::string& data) {
  size_t sent = 0;
  while (sent < data.size()) {
    const int n = ::send(s, data.data() + sent, (int)(data.size() - sent), 0);
    if (n <= 0) return false;
    sent += (size_t)n;
  }
  return true;
}

// One client at a time. A second connection waits in the listen backlog rather
// than opening a second stream: there is only ever one window.
void ServeClient(SOCKET c, const std::string& token, const WebSocketFeed::Provider& provider,
                 const std::atomic<bool>& stopping, std::atomic<int>& clients) {
  // Read the request head, bounded: a page that never sends \r\n\r\n is not a
  // page we are waiting for.
  // Bounded in time as well as size: a local process that connects and then
  // says nothing must not be able to hold the feed, and this runs on the one
  // accept thread, so a stall here is a frozen page.
  DWORD rcvMs = 5000;
  setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&rcvMs, sizeof(rcvMs));
  std::string head;
  char buf[1024];
  const ULONGLONG headDeadline = GetTickCount64() + 5000;
  while (head.find("\r\n\r\n") == std::string::npos && head.size() < 8192) {
    if (GetTickCount64() > headDeadline) return;
    const int n = ::recv(c, buf, sizeof(buf), 0);
    if (n <= 0) return;
    head.append(buf, (size_t)n);
  }
  if (wsproto::TokenFromRequest(head) != token) {
    const std::string deny =
        "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    SendAll(c, deny);
    return;
  }
  const size_t keyAt = head.find("Sec-WebSocket-Key: ");
  if (keyAt == std::string::npos) return;
  const size_t keyEnd = head.find("\r\n", keyAt);
  const std::string key = head.substr(keyAt + 19, keyEnd - keyAt - 19);
  if (!SendAll(c, wsproto::HandshakeResponse(key))) return;
  struct Counted {
    std::atomic<int>& n;
    explicit Counted(std::atomic<int>& a) : n(a) { ++n; }
    ~Counted() { --n; }
  } counted(clients);

  // Non-blocking from here: the loop sends, then listens for a close or a ping
  // for the rest of the interval.
  u_long nonblocking = 1;
  ioctlsocket(c, FIONBIO, &nonblocking);

  std::string pending;
  while (!stopping.load()) {
    if (!SendAll(c, wsproto::EncodeText(provider()))) return;

    for (int tick = 0; tick < 10 && !stopping.load(); ++tick) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      const int n = ::recv(c, buf, sizeof(buf), 0);
      if (n == 0) return;  // closed
      if (n < 0) {
        if (WSAGetLastError() != WSAEWOULDBLOCK) return;
        continue;
      }
      pending.append(buf, (size_t)n);
      for (;;) {
        wsproto::Frame frame;
        size_t used = 0;
        const auto r = wsproto::Decode(pending.data(), pending.size(), &frame, &used);
        if (r == wsproto::DecodeResult::NeedMore) break;
        if (r == wsproto::DecodeResult::Error) return;
        pending.erase(0, used);
        if (frame.opcode == 0x8) return;  // close
        if (frame.opcode == 0x9) {        // ping -> pong, unmasked
          std::string pong;
          pong.push_back((char)0x8A);
          pong.push_back((char)frame.payload.size());
          pong += frame.payload;
          if (!SendAll(c, pong)) return;
        }
      }
    }
  }
}

}  // namespace

WebSocketFeed::~WebSocketFeed() { stop(); }

bool WebSocketFeed::start(Provider provider, std::string* err) {
  provider_ = std::move(provider);
  token_ = RandomToken();

  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
    if (err) *err = "WSAStartup failed";
    return false;
  }

  const SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == INVALID_SOCKET) {
    if (err) *err = "socket() failed";
    return false;
  }
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 only, never a LAN address
  addr.sin_port = 0;                              // the OS picks a free port
  if (bind(s, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(s, 4) != 0) {
    if (err) *err = "bind/listen on 127.0.0.1 failed";
    closesocket(s);
    return false;
  }
  sockaddr_in bound{};
  int len = sizeof(bound);
  if (getsockname(s, (sockaddr*)&bound, &len) != 0) {
    if (err) *err = "getsockname failed";
    closesocket(s);
    return false;
  }
  port_ = ntohs(bound.sin_port);

  thread_ = std::thread([this, s] {
    while (!stopping_.load()) {
      const SOCKET c = ::accept(s, nullptr, nullptr);
      if (c == INVALID_SOCKET) {
        if (stopping_.load()) break;
        continue;
      }
      ServeClient(c, token_, provider_, stopping_, clients_);
      shutdown(c, SD_BOTH);
      closesocket(c);
    }
    closesocket(s);
  });
  return true;
}

void WebSocketFeed::stop() {
  if (stopping_.exchange(true)) return;
  if (thread_.joinable()) thread_.join();
  WSACleanup();
}
