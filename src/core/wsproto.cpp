#include "core/wsproto.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace wsproto {
namespace {

constexpr const char* kGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

inline uint32_t Rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

std::array<uint8_t, 20> Sha1(const std::string& in) {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  std::vector<uint8_t> msg(in.begin(), in.end());
  const uint64_t bits = (uint64_t)msg.size() * 8;
  msg.push_back(0x80);
  while (msg.size() % 64 != 56) msg.push_back(0);
  for (int i = 7; i >= 0; --i) msg.push_back((uint8_t)((bits >> (i * 8)) & 0xFF));

  for (size_t off = 0; off < msg.size(); off += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
      w[i] = ((uint32_t)msg[off + i * 4] << 24) | ((uint32_t)msg[off + i * 4 + 1] << 16) |
             ((uint32_t)msg[off + i * 4 + 2] << 8) | (uint32_t)msg[off + i * 4 + 3];
    }
    for (int i = 16; i < 80; ++i) w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5A827999u;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1u;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDCu;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6u;
      }
      const uint32_t t = Rol(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = Rol(b, 30);
      b = a;
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }

  std::array<uint8_t, 20> out{};
  for (int i = 0; i < 5; ++i) {
    out[i * 4] = (uint8_t)(h[i] >> 24);
    out[i * 4 + 1] = (uint8_t)(h[i] >> 16);
    out[i * 4 + 2] = (uint8_t)(h[i] >> 8);
    out[i * 4 + 3] = (uint8_t)h[i];
  }
  return out;
}

std::string Base64(const uint8_t* data, size_t len) {
  static const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((len + 2) / 3) * 4);
  size_t i = 0;
  for (; i + 2 < len; i += 3) {
    const uint32_t v = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8) | data[i + 2];
    out.push_back(kAlphabet[(v >> 18) & 63]);
    out.push_back(kAlphabet[(v >> 12) & 63]);
    out.push_back(kAlphabet[(v >> 6) & 63]);
    out.push_back(kAlphabet[v & 63]);
  }
  if (i + 1 == len) {
    const uint32_t v = (uint32_t)data[i] << 16;
    out.push_back(kAlphabet[(v >> 18) & 63]);
    out.push_back(kAlphabet[(v >> 12) & 63]);
    out.push_back('=');
    out.push_back('=');
  } else if (i + 2 == len) {
    const uint32_t v = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8);
    out.push_back(kAlphabet[(v >> 18) & 63]);
    out.push_back(kAlphabet[(v >> 12) & 63]);
    out.push_back(kAlphabet[(v >> 6) & 63]);
    out.push_back('=');
  }
  return out;
}

std::string Lower(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
  }
  return s;
}

}  // namespace

std::string AcceptKey(const std::string& clientKey) {
  const auto digest = Sha1(clientKey + kGuid);
  return Base64(digest.data(), digest.size());
}

std::string HandshakeResponse(const std::string& clientKey) {
  std::string out = "HTTP/1.1 101 Switching Protocols\r\n";
  out += "Upgrade: websocket\r\n";
  out += "Connection: Upgrade\r\n";
  out += "Sec-WebSocket-Accept: " + AcceptKey(clientKey) + "\r\n";
  out += "Cache-Control: no-store\r\n\r\n";
  return out;
}

std::string EncodeText(const std::string& payload) {
  std::string out;
  out.reserve(payload.size() + 10);
  out.push_back((char)0x81);  // FIN + text
  const size_t n = payload.size();
  if (n < 126) {
    out.push_back((char)n);
  } else if (n <= 0xFFFF) {
    out.push_back((char)126);
    out.push_back((char)((n >> 8) & 0xFF));
    out.push_back((char)(n & 0xFF));
  } else {
    out.push_back((char)127);
    for (int i = 7; i >= 0; --i) out.push_back((char)((uint64_t)n >> (i * 8)));
  }
  out += payload;
  return out;
}

std::string EncodeClose(unsigned code) {
  std::string out;
  out.push_back((char)0x88);
  out.push_back((char)2);
  out.push_back((char)((code >> 8) & 0xFF));
  out.push_back((char)(code & 0xFF));
  return out;
}

DecodeResult Decode(const char* data, size_t len, Frame* out, size_t* consumed) {
  if (consumed) *consumed = 0;
  if (len < 2) return DecodeResult::NeedMore;

  const uint8_t b0 = (uint8_t)data[0];
  const uint8_t b1 = (uint8_t)data[1];
  const bool masked = (b1 & 0x80) != 0;
  const uint8_t opcode = b0 & 0x0F;
  uint64_t length = b1 & 0x7F;
  size_t at = 2;

  if (!masked) return DecodeResult::Error;  // clients must mask
  if (length == 126) {
    if (len < at + 2) return DecodeResult::NeedMore;
    length = ((uint64_t)(uint8_t)data[at] << 8) | (uint8_t)data[at + 1];
    at += 2;
  } else if (length == 127) {
    if (len < at + 8) return DecodeResult::NeedMore;
    length = 0;
    for (int i = 0; i < 8; ++i) length = (length << 8) | (uint8_t)data[at + i];
    at += 8;
  }
  // A control frame is 125 bytes at most, and nothing we accept is larger than
  // a megabyte: a length outside that is a stream to stop, not to buffer.
  if ((opcode & 0x08) && (length > 125 || !(b0 & 0x80))) return DecodeResult::Error;
  if (length > (1u << 20)) return DecodeResult::Error;

  if (len < at + 4 + (size_t)length) return DecodeResult::NeedMore;
  const uint8_t* mask = (const uint8_t*)data + at;
  at += 4;

  out->opcode = opcode;
  out->fin = (b0 & 0x80) != 0;
  out->payload.assign(data + at, (size_t)length);
  for (size_t i = 0; i < out->payload.size(); ++i) {
    out->payload[i] = (char)((uint8_t)out->payload[i] ^ mask[i % 4]);
  }
  if (consumed) *consumed = at + (size_t)length;
  return DecodeResult::Ok;
}

std::string TokenFromRequest(const std::string& head) {
  const std::string line = Lower(head.substr(0, head.find("\r\n")));
  const size_t q = line.find("?token=");
  if (q == std::string::npos) return {};
  size_t start = q + 7;
  size_t end = line.find_first_of(" &", start);
  if (end == std::string::npos) end = line.size();
  return head.substr(start, end - start);  // hex only, no decoding needed
}

}  // namespace wsproto
