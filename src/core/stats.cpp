#include "core/stats.h"

#include <algorithm>
#include <sstream>

namespace stats {
namespace {
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}
void CivilFromDays(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t yy = (int64_t)yoe + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yy + (m <= 2));
}
}  // namespace

int64_t DayNumber(int year, int month, int day) { return DaysFromCivil(year, (unsigned)month, (unsigned)day); }

std::string DayText(int64_t day) {
  int y, m, d;
  CivilFromDays(day, y, m, d);
  char buf[16];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
  return buf;
}

void History::add(const std::string& app, int64_t day, uint64_t down, uint64_t up) {
  if (app.empty()) return;
  Day& d = h_[app][day];
  d.day = day;
  d.down += down;
  d.up += up;
}

void History::prune(int64_t today, int keepDays) {
  for (auto& kv : h_) {
    auto& days = kv.second;
    for (auto it = days.begin(); it != days.end();) {
      if (it->first < today - keepDays)
        it = days.erase(it);
      else
        ++it;
    }
  }
}

std::vector<Day> History::app(const std::string& app) const {
  std::vector<Day> out;
  auto it = h_.find(app);
  if (it == h_.end()) return out;
  for (auto& kv : it->second) out.push_back(kv.second);
  return out;
}

std::vector<std::string> History::apps() const {
  std::vector<std::string> out;
  for (auto& kv : h_) out.push_back(kv.first);
  return out;
}

uint64_t History::totalDown(const std::string& app) const {
  uint64_t t = 0;
  auto it = h_.find(app);
  if (it != h_.end())
    for (auto& kv : it->second) t += kv.second.down;
  return t;
}

uint64_t History::totalUp(const std::string& app) const {
  uint64_t t = 0;
  auto it = h_.find(app);
  if (it != h_.end())
    for (auto& kv : it->second) t += kv.second.up;
  return t;
}

std::string History::save() const {
  std::ostringstream o;
  for (auto& kv : h_)
    for (auto& d : kv.second) o << kv.first << '\t' << d.first << '\t' << d.second.down << '\t' << d.second.up << '\n';
  return o.str();
}

void History::load(const std::string& text) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    std::string app;
    int64_t day = 0;
    uint64_t down = 0, up = 0;
    if (!(ls >> app >> day >> down >> up)) continue;
    add(app, day, down, up);
  }
}

std::string CsvCell(const std::string& v) {
  // A cell that starts with one of these is a formula to Excel and Sheets, and
  // an app name can start with any of them. A leading apostrophe makes it text.
  bool risky = !v.empty() && (v[0] == '=' || v[0] == '+' || v[0] == '-' || v[0] == '@' || v[0] == '\t' ||
                              v[0] == '\r');
  bool quote = v.find(',') != std::string::npos || v.find('"') != std::string::npos ||
               v.find('\n') != std::string::npos;
  std::string out = risky ? "'" + v : v;
  if (quote) {
    std::string q = "\"";
    for (char ch : out) {
      if (ch == '"') q += "\"\"";
      else q += ch;
    }
    q += "\"";
    return q;
  }
  return out;
}

std::string History::csv() const {
  std::ostringstream o;
  // The byte order mark: without it Excel on an Arabic Windows reads the file
  // in the local code page and shows app names as garbage.
  o << "\xEF\xBB\xBF";
  o << "app,day,date,down_bytes,up_bytes\n";
  for (auto& kv : h_)
    for (auto& d : kv.second)
      o << CsvCell(kv.first) << ',' << d.first << ',' << DayText(d.first) << ',' << d.second.down << ','
        << d.second.up << '\n';
  return o.str();
}

const char* VerdictName(Verdict v) {
  switch (v) {
    case Verdict::Allowed: return "allowed";
    case Verdict::Blocked: return "blocked";
    case Verdict::Limited: return "limited";
    case Verdict::QuotaBlocked: return "quota-blocked";
    case Verdict::GameMode: return "game-mode";
    case Verdict::Panic: return "panic";
  }
  return "allowed";
}

std::string FormatEntry(const Entry& e) {
  std::ostringstream o;
  o << e.ts << '\t' << e.app << '\t' << e.remote << '\t' << e.remotePort << '\t' << (int)e.proto << '\t'
    << VerdictName(e.verdict) << '\t' << e.rule << '\n';
  return o.str();
}

bool ParseEntry(const std::string& line, Entry* out) {
  if (!out) return false;
  std::istringstream ls(line);
  std::string ts, app, remote, port, proto, verdict, rule;
  if (!std::getline(ls, ts, '\t')) return false;
  if (!std::getline(ls, app, '\t')) return false;
  if (!std::getline(ls, remote, '\t')) return false;
  if (!std::getline(ls, port, '\t')) return false;
  if (!std::getline(ls, proto, '\t')) return false;
  if (!std::getline(ls, verdict, '\t')) return false;
  std::getline(ls, rule);
  // Digits only, and a value that cannot overflow: a corrupt line must make the
  // entry unreadable, never throw out of the log reader and take the app with it.
  auto num = [](const std::string& s, long long& v) {
    if (s.empty() || s.size() > 18) return false;
    long long out = 0;
    for (char c : s) {
      if (c < '0' || c > '9') return false;
      out = out * 10 + (c - '0');
    }
    v = out;
    return true;
  };
  long long t = 0, p = 0, pr = 0;
  if (!num(ts, t) || !num(port, p) || !num(proto, pr)) return false;
  out->ts = t;
  out->app = app;
  out->remote = remote;
  out->remotePort = (uint16_t)p;
  out->proto = (uint8_t)pr;
  out->rule = rule;
  out->verdict = Verdict::Allowed;
  for (int i = 0; i <= (int)Verdict::Panic; i++) {
    Verdict v = (Verdict)i;
    if (verdict == VerdictName(v)) out->verdict = v;
  }
  return true;
}

std::string TrimLog(const std::string& text, size_t maxLines) {
  size_t lines = 0;
  for (char c : text)
    if (c == '\n') lines++;
  if (lines <= maxLines) return text;
  // Keep the newest half: find the byte offset of the line at `lines - maxLines/2`.
  size_t keepFrom = lines - maxLines / 2;
  size_t seen = 0;
  for (size_t i = 0; i < text.size(); i++) {
    if (text[i] == '\n' && ++seen == keepFrom) return text.substr(i + 1);
  }
  return text;
}

}  // namespace stats
