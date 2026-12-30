#pragma once
#include <cstddef>
#include <string>

// The WebSocket wire format, with no sockets in it.
//
// Everything the engine's feed needs to speak RFC 6455 lives here as pure
// functions, so the handshake and the framing can be compiled and tested on
// any machine - including CI without a Windows box - and websocket.cpp only
// has to move bytes.
namespace wsproto {

// RFC 6455 4.2.2: base64(SHA1(key + GUID)).
std::string AcceptKey(const std::string& clientKey);

// The complete 101 response for a request that carried `clientKey`.
std::string HandshakeResponse(const std::string& clientKey);

// Server to client, one unmasked text frame.
std::string EncodeText(const std::string& payload);

// Server to client close frame.
std::string EncodeClose(unsigned code);

struct Frame {
  int opcode = 0;
  bool fin = true;
  std::string payload;
};

enum class DecodeResult { NeedMore, Ok, Error };

// Decodes one frame from the front of `data`. Client frames must be masked;
// anything else is a protocol error rather than something to guess at. On Ok,
// `*consumed` is how many bytes the frame occupied.
DecodeResult Decode(const char* data, size_t len, Frame* out, size_t* consumed);

// The token from "GET /?token=..." in a request head, "" when absent.
std::string TokenFromRequest(const std::string& head);

}  // namespace wsproto
