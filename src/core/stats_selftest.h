#pragma once
#include <ostream>
#include <string>
#include "core/stats.h"

// CI check of the history and the connection log: day numbers, pruning, the
// round trip through the saved text, the CSV, and the log cap.
inline int RunStatsTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << n << " " << d << "\n";
  };
  check("day-number", stats::DayNumber(1970, 1, 1) == 0, "epoch");
  check("day-text", stats::DayText(stats::DayNumber(2026, 12, 6)) == "2026-12-06", stats::DayText(stats::DayNumber(2026, 12, 6)));
  check("day-roundtrip", stats::DayNumber(2026, 12, 6) - stats::DayNumber(2026, 12, 5) == 1, "consecutive");

  stats::History h;
  const int64_t today = stats::DayNumber(2026, 12, 6);
  h.add("chrome.exe", today, 1000, 200);
  h.add("chrome.exe", today, 500, 0);
  h.add("chrome.exe", today - 1, 700, 100);
  h.add("discord.exe", today, 50, 50);
  auto c = h.app("chrome.exe");
  check("same-day-adds", c.size() == 2 && c.back().down == 1500 && c.back().up == 200, "two lines merged into one day");
  check("totals", h.totalDown("chrome.exe") == 2200 && h.totalUp("chrome.exe") == 300, "across days");
  check("apps", h.apps().size() == 2, "two apps");
  std::string saved = h.save();
  stats::History h2;
  h2.load(saved);
  check("save-load", h2.totalDown("chrome.exe") == 2200, "reloaded");
  std::string bad = "garbage line without tabs\nchrome.exe\t" + std::to_string(today) + "\t10\t5\n";
  stats::History h3;
  h3.load(bad);
  check("bad-line-skipped", h3.totalDown("chrome.exe") == 10, "only the good line");
  std::string csv = h.csv();
  check("csv-bom", csv.rfind("\xEF\xBB\xBF" "app,day,date,down_bytes,up_bytes\n", 0) == 0, "BOM then header");
  check("csv-formula-safe", stats::CsvCell("=cmd|x") == "'=cmd|x" && stats::CsvCell("chrome.exe") == "chrome.exe" &&
                                stats::CsvCell("a,b") == "\"a,b\"",
        "formula and comma");
  check("csv-date", csv.find("2026-12-06") != std::string::npos, "date column");

  h.prune(today, 1);
  check("prune-keeps-yesterday", h.totalDown("chrome.exe") == 2200, "keep 1 day keeps today and yesterday");
  h.prune(today, 0);
  check("prune-drops-older", h.totalDown("chrome.exe") == 1500, "keep 0 days: only today");

  stats::Entry e;
  e.ts = 1765000000;
  e.app = "chrome.exe";
  e.remote = "1.1.1.1";
  e.remotePort = 443;
  e.proto = 6;
  e.verdict = stats::Verdict::Blocked;
  e.rule = "rule:chrome.exe";
  std::string line = stats::FormatEntry(e);
  stats::Entry back;
  check("entry-roundtrip", stats::ParseEntry(line, &back) && back.app == "chrome.exe" && back.remotePort == 443 &&
                               back.verdict == stats::Verdict::Blocked && back.rule == "rule:chrome.exe",
        "tab separated");
  check("entry-verdict-name", std::string(stats::VerdictName(stats::Verdict::QuotaBlocked)) == "quota-blocked", "quota-blocked");
  check("entry-rejects-garbage", !stats::ParseEntry("not a log line", &back), "garbage");

  std::string log;
  for (int i = 0; i < 100; i++) {
    stats::Entry x = e;
    x.ts = 1765000000 + i;
    log += stats::FormatEntry(x);
  }
  std::string trimmed = stats::TrimLog(log, 50);
  size_t n = 0;
  for (char ch : trimmed)
    if (ch == '\n') n++;
  check("log-trim", n == 25, "kept the newest half: " + std::to_string(n));
  check("trim-keeps-newest", stats::ParseEntry(trimmed.substr(trimmed.rfind('\n', trimmed.size() - 2) + 1), &back) && back.ts == 1765000000 + 99, "last line is the newest");
  return fails ? 1 : 0;
}
