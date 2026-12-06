#pragma once
#include <cstdint>
#include <string>

// The wire between the service, which owns the engine, and the window, which
// only draws and asks. A frame is a 4-byte little-endian body length, one byte
// of type, then the body (JSON text). No Windows calls here, so CI tests the
// framing on its own: a message split across reads, two messages in one read,
// a length that cannot be believed.
namespace ipc {

constexpr uint32_t kMaxFrame = 1u << 20;  // 1 MiB: a config with a thousand rules

enum class Type : uint8_t { Request = 1, Reply = 2, Event = 3 };

// A pipe name both sides agree on. A single backslash in the name, as Windows
// wants it: \\.\pipe\FlowLockIPC.
extern const wchar_t* kPipeName;

std::string Encode(Type t, const std::string& body);

// Reassembles frames from a stream that arrives in whatever pieces the pipe
// hands over. Once the stream is bad it stays bad: a length that cannot be
// believed means the two sides disagree, and guessing is worse than stopping.
class Parser {
 public:
  void feed(const char* data, size_t n);
  bool next(Type& t, std::string& body);
  bool bad() const { return bad_; }
  std::string error() const { return err_; }
  size_t pending() const { return buf_.size(); }

 private:
  std::string buf_;
  bool bad_ = false;
  std::string err_;
};

// The commands the window may send. Kept as plain strings so a typo in one
// side is a compile error, not a silent no-op over the pipe.
namespace cmd {
inline constexpr const char* kStatus = "status";
inline constexpr const char* kSnapshot = "snapshot";
inline constexpr const char* kGetConfig = "config.get";
inline constexpr const char* kSetConfig = "config.set";
inline constexpr const char* kPanic = "panic";
inline constexpr const char* kGameEngage = "game.engage";
inline constexpr const char* kGameDisengage = "game.disengage";
inline constexpr const char* kQuotaTopUp = "quota.topup";
inline constexpr const char* kQuotaReset = "quota.reset";
inline constexpr const char* kHistory = "history";
inline constexpr const char* kConnections = "connections";
inline constexpr const char* kExport = "export";
inline constexpr const char* kEvents = "events";
inline constexpr const char* kLineMeasure = "line.measure";
}  // namespace cmd

}  // namespace ipc
