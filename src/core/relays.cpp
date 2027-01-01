#include "core/relays.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <thread>

#include "util.h"

namespace relays {
namespace {

// Set from the app's own loop: true while a mode is on. It starts paused so a
// launch can never fetch the list before the app has looked at its own modes -
// the loop clears it as soon as it knows nothing is on.
std::atomic<bool> g_paused{true};

std::mutex g_m;
Snapshot g_snap;
std::vector<vpngate::Relay> g_relays;
std::string g_sel;
bool g_loaded = false;
std::thread g_worker;
std::atomic<bool> g_busy{false};
uint64_t g_lastTryMs = 0;
std::string g_host;        // the address that answered last time, guarded by g_m
std::string g_lastError;   // the plain sentence about the last failed fetch
bool g_httpsOnly = false;
uint64_t g_lastTryUnix = 0;

const uint64_t kRefreshMs = 30ull * 60ull * 1000ull;  // 30 minutes
const uint64_t kStaleAfterS = 24ull * 60ull * 60ull;  // a cache this old reads as stale

std::wstring DirW() {
  wchar_t buf[MAX_PATH] = {0};
  DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return std::wstring();
  return std::wstring(buf) + L"\\FlowLock\\vpn";
}
std::wstring CacheW() { return DirW() + L"\\relays-cache.txt"; }
std::wstring SelW() { return DirW() + L"\\country.txt"; }
std::wstring HostW() { return DirW() + L"\\host.txt"; }
std::wstring LogW() { return DirW() + L"\\fetch-log.txt"; }

// The list that shipped with the installer. A first run on a line where the
// site is blocked would otherwise have nothing to show at all.
std::wstring SeedW() {
  wchar_t exe[MAX_PATH] = {0};
  const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return std::wstring();
  std::wstring path(exe, n);
  const size_t slash = path.find_last_of(L'\\');
  if (slash == std::wstring::npos) return std::wstring();
  return path.substr(0, slash) + L"\\relays-seed.txt";
}

bool ReadText(const std::wstring& path, std::string& out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  char buf[8192];
  DWORD got = 0;
  out.clear();
  while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) {
    out.append(buf, got);
    if (out.size() > 4 * 1024 * 1024) break;
  }
  CloseHandle(h);
  return true;
}

bool WriteText(const std::wstring& path, const std::string& body) {
  const std::wstring dir = DirW();
  const std::wstring root = dir.substr(0, dir.find_last_of(L'\\'));
  CreateDirectoryW(root.c_str(), nullptr);
  CreateDirectoryW(dir.c_str(), nullptr);
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD wrote = 0;
  const bool ok = WriteFile(h, body.data(), (DWORD)body.size(), &wrote, nullptr) &&
                  wrote == body.size();
  CloseHandle(h);
  return ok;
}

// The cache is the last good response verbatim plus when it was taken, so a
// reload goes through exactly the same validation as a fresh fetch.
void WriteCache(const std::string& body, uint64_t fetchedAt) {
  WriteText(CacheW(), "fetched=" + std::to_string((unsigned long long)fetchedAt) + "\n" + body);
}

void Apply(const std::string& body, uint64_t fetchedAt, bool fromCache) {
  std::vector<vpngate::Relay> list;
  if (!vpngate::Parse(body, list)) return;
  std::vector<Country> countries = vpngate::Countries(list);
  std::lock_guard<std::mutex> lk(g_m);
  g_relays = list;
  g_snap.countries = countries;
  g_snap.have = true;
  g_snap.fetchedAt = fetchedAt;
  g_snap.relays = (int)list.size();
  if (!fromCache) {
    g_snap.stale = false;
    g_snap.demo = false;
  } else {
    const uint64_t now = (uint64_t)time(nullptr);
    g_snap.stale = fetchedAt == 0 || (now > fetchedAt + kStaleAfterS);
  }
}

// One line per attempt, kept on disk: when the list will not load on a machine
// we cannot see, this file is the evidence.
void LogLine(const std::string& line) {
  const std::wstring path = LogW();
  HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return;
  const std::string stamped = std::to_string((unsigned long long)time(nullptr)) + " " + line + "\n";
  DWORD wrote = 0;
  WriteFile(h, stamped.data(), (DWORD)stamped.size(), &wrote, nullptr);
  CloseHandle(h);
}

void Load() {
  {
    std::lock_guard<std::mutex> lk(g_m);
    if (g_loaded) return;
    g_loaded = true;
  }
  std::string sel;
  if (ReadText(SelW(), sel)) {
    g_sel.clear();
    for (char c : sel)
      if (isalnum((unsigned char)c)) g_sel.push_back((char)toupper((unsigned char)c));
  }
  std::string host;
  if (ReadText(HostW(), host)) {
    std::lock_guard<std::mutex> lk(g_m);
    g_host = host;
  }
  std::string text;
  if (!ReadText(CacheW(), text)) {
    // No cache yet: the list that came with the installer is better than an
    // empty tab, and it is marked stale so it is never presented as current.
    std::string seed;
    if (ReadText(SeedW(), seed)) Apply(seed, 0, true);
    return;
  }
  uint64_t at = 0;
  if (text.rfind("fetched=", 0) == 0) {
    const size_t nl = text.find('\n');
    at = (uint64_t)strtoull(text.substr(8, nl == std::string::npos ? 0 : nl - 8).c_str(), nullptr, 10);
    text = nl == std::string::npos ? std::string() : text.substr(nl + 1);
  }
  Apply(text, at, true);
}

}  // namespace

// Outside the file's own namespace block so it has external linkage: the point
// of this one is that another file can say what it is about to dial.
void Note(const std::string& line) { LogLine(line); }

void SetPaused(bool on) { g_paused.store(on); }

std::string CachePathText() { return Narrow(CacheW()); }

Snapshot Current() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_snap;
}

void RefreshAsync() {
  Load();
  if (g_busy) return;
  g_busy = true;
  g_lastTryMs = GetTickCount64();
  if (g_worker.joinable()) g_worker.join();
  g_worker = std::thread([] {
    RefreshNow();
    g_busy = false;
  });
}

bool RefreshNow() {
  Load();
  std::string body;
  std::vector<vpngate::Relay> list;
  std::string prefer;
  {
    std::lock_guard<std::mutex> lk(g_m);
    prefer = g_host;
  }
  vpngate::FetchInfo info;
  bool httpsOnly = false;
  {
    std::lock_guard<std::mutex> lk(g_m);
    httpsOnly = g_httpsOnly;
  }
  const bool got = vpngate::Fetch(body, info, prefer, httpsOnly);
  std::string why;
  if (!got) {
    why = info.summary.empty() ? "the list could not be fetched" : info.summary;
  } else if (!vpngate::Parse(body, list)) {
    why = "the answer from " + info.url + " was not a relay list (" +
          std::to_string(body.size()) + " bytes)";
  } else {
    const uint64_t now = (uint64_t)time(nullptr);
    WriteCache(body, now);
    Apply(body, now, false);
    {
      std::lock_guard<std::mutex> lk(g_m);
      g_host = info.url;
      g_lastError.clear();
      g_lastTryUnix = now;
    }
    WriteText(HostW(), info.url);
    LogLine("ok " + info.url + " bytes=" + std::to_string(body.size()) +
            (info.plainHttp ? " plain-http" : ""));
    return true;
  }
  // The API is undocumented and will eventually answer with an error page or
  // nothing: keep the last good list, say that it is old, and say why this try
  // failed instead of leaving him with "not loaded yet".
  {
    std::lock_guard<std::mutex> lk(g_m);
    if (g_snap.have) g_snap.stale = true;
    g_lastError = why;
    g_lastTryUnix = (uint64_t)time(nullptr);
  }
  LogLine("fail " + why);
  for (const auto& a : info.attempts)
    LogLine("  try " + a.url + (a.proxy ? " proxy" : " direct") +
            " status=" + std::to_string(a.status) + " err=" + std::to_string(a.error) +
            " bytes=" + std::to_string(a.bytes) + " ms=" + std::to_string(a.ms) +
            (a.why.empty() ? "" : " " + a.why));
  return false;
}

void Tick() {
  Load();
  if (g_paused.load()) return;  // a mode is on: no list refresh of our own
  if (g_busy) return;
  {
    std::lock_guard<std::mutex> lk(g_m);
    if (g_snap.demo) return;
  }
  const uint64_t now = GetTickCount64();
  if (g_lastTryMs && now - g_lastTryMs < kRefreshMs) return;
  RefreshAsync();
}

std::string SelectedCode() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_sel;
}

void Select(const std::string& code) {
  Load();
  std::string clean;
  for (char c : code)
    if (isalnum((unsigned char)c)) clean.push_back((char)toupper((unsigned char)c));
  {
    std::lock_guard<std::mutex> lk(g_m);
    g_sel = clean;
  }
  if (clean.empty()) {
    DeleteFileW(SelW().c_str());
  } else {
    WriteText(SelW(), clean);
  }
}

bool FindSelected(Country* out) {
  const std::string code = SelectedCode();
  if (code.empty()) return false;
  const Snapshot s = Current();
  for (const auto& c : s.countries)
    if (c.code == code) {
      if (out) *out = c;
      return true;
    }
  return false;
}

bool MissingRelay() {
  const std::string code = SelectedCode();
  if (code.empty()) return false;
  const Snapshot s = Current();
  if (!s.have) return false;
  for (const auto& c : s.countries)
    if (c.code == code) return false;
  return true;
}

std::string LastHost() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_host;
}

std::string LastError() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_lastError;
}

uint64_t LastTryUnix() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_lastTryUnix;
}

void SetHttpsOnly(bool on) {
  std::lock_guard<std::mutex> lk(g_m);
  g_httpsOnly = on;
}

bool HttpsOnly() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_httpsOnly;
}

int TotalRelays() {
  const Snapshot s = Current();
  return s.relays;
}

std::vector<vpngate::Relay> Relays() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_relays;
}

bool PickRelay(const std::string& code, vpngate::Relay& out) {
  const std::vector<vpngate::Relay> list = Relays();
  std::vector<const vpngate::Relay*> cands;
  for (const auto& r : list)
    if (r.countryCode == code && !r.config.empty()) cands.push_back(&r);
  if (cands.empty()) return false;
  // A tcp relay can be checked with a plain connect before committing; a udp
  // relay cannot, so it is taken on the published order.
  int probed = 0;
  for (const auto* r : cands) {
    if (r->proto != "tcp") {
      out = *r;
      return true;
    }
    if (probed >= 3) break;
    probed++;
    if (vpngate::Probe(*r, 1500)) {
      out = *r;
      return true;
    }
  }
  out = *cands.front();
  return true;
}

void UseDemoList() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  g_snap.countries = {
      {"AE", "UAE", 2},        {"DE", "Germany", 6},  {"FR", "France", 4},
      {"GB", "United Kingdom", 5}, {"JP", "Japan", 48}, {"KR", "Korea", 29},
      {"NL", "Netherlands", 4}, {"RU", "Russia", 8},   {"TH", "Thailand", 1},
      {"US", "United States", 2}, {"VN", "Vietnam", 1},
  };
  std::sort(g_snap.countries.begin(), g_snap.countries.end(),
            [](const Country& a, const Country& b) { return a.name < b.name; });
  g_snap.have = true;
  g_snap.stale = false;
  g_snap.demo = true;
  g_snap.relays = 110;
  g_snap.fetchedAt = (uint64_t)time(nullptr);
  if (g_sel.empty()) g_sel = "JP";
}

void DebugSet(const std::vector<Country>& list, bool have, bool stale) {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  g_snap.countries = list;
  g_snap.have = have;
  g_snap.stale = stale;
  g_snap.demo = false;
}

}  // namespace relays
