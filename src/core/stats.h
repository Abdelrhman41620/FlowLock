#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Long-term statistics and the connection log.
//
// Two records, both plain text so nothing can corrupt them and he can open them
// himself:
//   - a daily total per app (down and up), kept for 90 days, saved as one line
//     per app and day;
//   - a connection log, one line per connection decision, rotated daily, with
//     the rule that decided it, so "why was this blocked" has an answer.
//
// No Windows calls here; CI drives it with a fake clock (--stats-selftest).
namespace stats {

struct Day {
  int64_t day = 0;  // days since 1970-01-01, local time
  uint64_t down = 0, up = 0;
};

// Per-app history, oldest first per app.
class History {
 public:
  void add(const std::string& app, int64_t day, uint64_t down, uint64_t up);
  // Drops days older than keepDays before `today`.
  void prune(int64_t today, int keepDays);
  // Sums per day for one app, and the last `days` days of the whole machine.
  std::vector<Day> app(const std::string& app) const;
  std::vector<std::string> apps() const;
  std::string save() const;
  void load(const std::string& text);
  // CSV for the export button: app,day,date,down_bytes,up_bytes.
  std::string csv() const;
  uint64_t totalDown(const std::string& app) const;
  uint64_t totalUp(const std::string& app) const;

 private:
  std::map<std::string, std::map<int64_t, Day>> h_;
};

// Days since 1970-01-01 for a local date.
int64_t DayNumber(int year, int month, int day);
// "2026-12-06" for a day number.
std::string DayText(int64_t day);

enum class Verdict { Allowed, Blocked, Limited, QuotaBlocked, GameMode, Panic };
const char* VerdictName(Verdict v);

// One CSV cell: neutralised against formula injection and quoted when it needs
// to be, so an app called "-something" cannot run as a formula in the sheet.
std::string CsvCell(const std::string& v);

struct Entry {
  int64_t ts = 0;          // unix seconds
  std::string app;
  std::string remote;      // dotted address, "" when unknown
  uint16_t remotePort = 0;
  uint8_t proto = 0;
  Verdict verdict = Verdict::Allowed;
  std::string rule;        // what decided it: "rule:chrome.exe", "quota:q1", "game mode"
};

// One line per entry, tab separated. Parsing is strict: a malformed line is
// skipped rather than guessed at.
std::string FormatEntry(const Entry& e);
bool ParseEntry(const std::string& line, Entry* out);

// The log is capped so it cannot grow without limit: when a file passes
// maxLines, the oldest half is dropped.
std::string TrimLog(const std::string& text, size_t maxLines);

}  // namespace stats
