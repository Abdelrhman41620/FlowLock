#pragma once
#include <ostream>
#include <string>
#include "core/wsproto.h"

// CI check of the WebSocket wire format, runnable anywhere: the accept key
// against the RFC's own vector, the three frame length encodings, masked client
// frames, a frame split across reads, and the token the request carries.
inline int RunWsProtoTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* name, bool ok, const std::string& detail) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << name << " " << detail << "\n";
  };

  // RFC 6455 1.3, the example every implementation is checked against.
  const std::string accept = wsproto::AcceptKey("dGhlIHNhbXBsZSBub25jZQ==");
  check("accept-key", accept == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", accept);

  const std::string head = wsproto::HandshakeResponse("dGhlIHNhbXBsZSBub25jZQ==");
  check("handshake-101", head.rfind("HTTP/1.1 101 Switching Protocols\r\n", 0) == 0, "status line");
  check("handshake-accept",
        head.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != std::string::npos,
        "accept header echoed");

  // Server to client: one text frame, length encoded by size.
  for (const size_t n : {size_t(5), size_t(300), size_t(70000)}) {
    const std::string payload(n, 'x');
    const std::string frame = wsproto::EncodeText(payload);
    bool header_ok = false;
    if (n < 126) {
      header_ok = (uint8_t)frame[1] == (uint8_t)n && frame.size() == n + 2;
    } else if (n <= 0xFFFF) {
      header_ok = (uint8_t)frame[1] == 126 && (uint8_t)frame[2] == (uint8_t)(n >> 8) &&
                  (uint8_t)frame[3] == (uint8_t)(n & 0xFF) && frame.size() == n + 4;
    } else {
      header_ok = (uint8_t)frame[1] == 127 && frame.size() == n + 10;
    }
    check("encode-length", header_ok, std::to_string(n) + " byte payload");
    check("encode-opcode", ((uint8_t)frame[0] & 0x0F) == 0x1 && ((uint8_t)frame[0] & 0x80),
          "FIN + text");
  }

  // A masked client text frame decodes, and its payload comes back unmasked.
  {
    const std::string body = "hello";
    const uint8_t mask[4] = {0x11, 0x22, 0x33, 0x44};
    std::string frame;
    frame.push_back((char)0x81);
    frame.push_back((char)(0x80 | body.size()));
    for (int i = 0; i < 4; ++i) frame.push_back((char)mask[i]);
    for (size_t i = 0; i < body.size(); ++i) frame.push_back((char)(body[i] ^ mask[i % 4]));
    wsproto::Frame out;
    size_t used = 0;
    const auto r = wsproto::Decode(frame.data(), frame.size(), &out, &used);
    check("decode-masked", r == wsproto::DecodeResult::Ok && out.payload == body && used == frame.size(),
          "payload round-trips");
    check("decode-opcode-text", out.opcode == 0x1, "text opcode");
  }

  // Split across two reads: nothing until the bytes are there, then the frame.
  {
    const std::string body = std::string(200, 'y');
    const uint8_t mask[4] = {0x01, 0x02, 0x03, 0x04};
    std::string frame;
    frame.push_back((char)0x81);
    frame.push_back((char)(0x80 | 126));
    frame.push_back((char)((body.size() >> 8) & 0xFF));
    frame.push_back((char)(body.size() & 0xFF));
    for (int i = 0; i < 4; ++i) frame.push_back((char)mask[i]);
    for (size_t i = 0; i < body.size(); ++i) frame.push_back((char)(body[i] ^ mask[i % 4]));

    wsproto::Frame out;
    size_t used = 0;
    const auto first = wsproto::Decode(frame.data(), 10, &out, &used);
    check("decode-partial", first == wsproto::DecodeResult::NeedMore, "waits for the rest");
    const auto second = wsproto::Decode(frame.data(), frame.size(), &out, &used);
    check("decode-complete", second == wsproto::DecodeResult::Ok && out.payload == body,
          "200 bytes after the split");
  }

  // An unmasked client frame is a protocol error, not something to accept.
  {
    const std::string frame = wsproto::EncodeText("nope");
    wsproto::Frame out;
    size_t used = 0;
    const auto r = wsproto::Decode(frame.data(), frame.size(), &out, &used);
    check("decode-unmasked-rejected", r == wsproto::DecodeResult::Error, "clients must mask");
  }

  // The token the UI carries, and the request without one.
  {
    const std::string req = "GET /?token=abc123 HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
    check("token-parse", wsproto::TokenFromRequest(req) == "abc123", "query token");
    check("token-absent",
          wsproto::TokenFromRequest("GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n").empty(),
          "no token, no access");
  }

  f << (fails == 0 ? "wsproto: all checks passed\n" : "wsproto: failures above\n");
  return fails;
}
