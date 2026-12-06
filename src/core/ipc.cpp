#include "core/ipc.h"

namespace ipc {

const wchar_t* kPipeName = L"\\\\.\\pipe\\FlowLockIPC";

std::string Encode(Type t, const std::string& body) {
  // The reader rejects anything over kMaxFrame and treats a bad length as a dead
  // stream, so an oversized frame must never leave here: it comes back empty and
  // the caller answers with a small error instead.
  if (body.size() + 1 > kMaxFrame) return std::string();
  std::string out;
  uint32_t n = (uint32_t)(body.size() + 1);
  out.reserve(4 + n);
  out.push_back((char)(n & 0xff));
  out.push_back((char)((n >> 8) & 0xff));
  out.push_back((char)((n >> 16) & 0xff));
  out.push_back((char)((n >> 24) & 0xff));
  out.push_back((char)t);
  out += body;
  return out;
}

void Parser::feed(const char* data, size_t n) {
  if (bad_ || n == 0) return;
  buf_.append(data, n);
}

bool Parser::next(Type& t, std::string& body) {
  if (bad_) return false;
  if (buf_.size() < 5) return false;
  uint32_t n = (uint32_t)(uint8_t)buf_[0] | ((uint32_t)(uint8_t)buf_[1] << 8) |
               ((uint32_t)(uint8_t)buf_[2] << 16) | ((uint32_t)(uint8_t)buf_[3] << 24);
  if (n < 1 || n > kMaxFrame) {
    bad_ = true;
    err_ = "frame length " + std::to_string(n) + " is outside 1.." + std::to_string(kMaxFrame);
    buf_.clear();
    return false;
  }
  uint8_t ty = (uint8_t)buf_[4];
  if (ty < (uint8_t)Type::Request || ty > (uint8_t)Type::Event) {
    bad_ = true;
    err_ = "unknown frame type " + std::to_string((int)ty);
    buf_.clear();
    return false;
  }
  if (buf_.size() < 4 + (size_t)n) return false;  // the rest has not arrived yet
  t = (Type)ty;
  body.assign(buf_, 5, (size_t)n - 1);
  buf_.erase(0, 4 + (size_t)n);
  return true;
}

}  // namespace ipc
