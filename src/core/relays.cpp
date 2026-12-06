#include "core/relays.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>

#include "util.h"

namespace relays {
namespace {

std::mutex g_m;
Snapshot g_snap;
std::string g_sel;
bool g_loaded = false;
std::thread g_worker;
std::atomic<bool> g_busy{false};
uint64_t g_lastTryMs = 0;

const uint64_t kRefreshMs = 30ull * 60ull * 1000ull;  // 30 minutes
const uint64_t kStaleAfterS = 24ull * 60ull * 60ull;  // a cache this old reads as stale

std::wstring DirW() {
  wchar_t buf[MAX_PATH] = {0};
  DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return std::wstring();
  return std::wstring(buf) + L"\\FlowLock\\vpn";
}
std::wstring CacheW() { return DirW() + L"\\relays-cache.json"; }
std::wstring SelW() { return DirW() + L"\\country.txt"; }
std::wstring UrlW() { return DirW() + L"\\relays-url.txt"; }

bool ReadText(const std::wstring& path, std::string& out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  char buf[4096];
  DWORD got = 0;
  out.clear();
  while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) {
    out.append(buf, got);
    if (out.size() > 256 * 1024) break;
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

// ---- tiny JSON reader -----------------------------------------------------
// The list is a flat array of objects; a full parser would be more machinery
// than the shape needs.

void SkipWs(const std::string& s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
}

bool ReadString(const std::string& s, size_t& i, std::string& out) {
  if (i >= s.size() || s[i] != '"') return false;
  i++;
  out.clear();
  while (i < s.size() && s[i] != '"') {
    char c = s[i++];
    if (c == '\\' && i < s.size()) {
      char e = s[i++];
      out.push_back(e == 'n' ? ' ' : e);
    } else {
      out.push_back(c);
    }
  }
  if (i >= s.size()) return false;
  i++;  // closing quote
  return true;
}

// Value of "key" inside one object, as text (strings unquoted, numbers bare).
bool Field(const std::string& obj, const char* key, std::string& out) {
  const std::string pat = std::string("\"") + key + "\"";
  size_t at = obj.find(pat);
  if (at == std::string::npos) return false;
  size_t i = at + pat.size();
  SkipWs(obj, i);
  if (i >= obj.size() || obj[i] != ':') return false;
  i++;
  SkipWs(obj, i);
  if (i < obj.size() && obj[i] == '"') return ReadString(obj, i, out);
  size_t start = i;
  while (i < obj.size() && obj[i] != ',' && obj[i] != '}' && obj[i] != ' ') i++;
  out = obj.substr(start, i - start);
  return !out.empty();
}

std::string Upper(std::string s) {
  for (auto& c : s) c = (char)toupper((unsigned char)c);
  return s;
}

// ---- source --------------------------------------------------------------

bool HttpGet(const std::string& url, std::string& out, std::string& err) {
  const std::wstring wurl = Widen(url);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256] = {0};
  wchar_t path[2048] = {0};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 255;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 2047;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
    err = "bad url";
    return false;
  }
  HINTERNET ses = WinHttpOpen(L"FlowLock/1.3", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) {
    err = "open";
    return false;
  }
  WinHttpSetTimeouts(ses, 8000, 8000, 8000, 8000);
  HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
  if (!con) {
    WinHttpCloseHandle(ses);
    err = "connect";
    return false;
  }
  const DWORD flags = uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET req = WinHttpOpenRequest(con, L"GET", path[0] ? path : L"/", nullptr,
                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  bool ok = false;
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                                0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
    if (status == 200) {
      out.clear();
      char buf[4096];
      DWORD got = 0;
      while (WinHttpReadData(req, buf, sizeof buf, &got) && got > 0) {
        out.append(buf, got);
        if (out.size() > 1024 * 1024) break;
      }
      ok = !out.empty();
    } else {
      err = "http " + std::to_string((int)status);
    }
  } else {
    err = "request";
  }
  if (req) WinHttpCloseHandle(req);
  WinHttpCloseHandle(con);
  WinHttpCloseHandle(ses);
  return ok;
}

void SortByName(std::vector<Country>& list) {
  std::sort(list.begin(), list.end(), [](const Country& a, const Country& b) {
    if (a.name != b.name) return a.name < b.name;
    return a.code < b.code;
  });
}

void WriteCache(const std::vector<Country>& list, uint64_t fetchedAt) {
  std::string body = "{\"fetched\":" + std::to_string((unsigned long long)fetchedAt) + ",\"countries\":[";
  for (size_t i = 0; i < list.size(); i++) {
    if (i) body += ",";
    body += "{\"code\":\"" + list[i].code + "\",\"name\":\"" + list[i].name + "\",\"relays\":" +
            std::to_string(list[i].relays) + "}";
  }
  body += "]}";
  WriteText(CacheW(), body);
}

void Load() {
  std::lock_guard<std::mutex> lk(g_m);
  if (g_loaded) return;
  g_loaded = true;
  std::string text, sel;
  if (ReadText(SelW(), sel)) {
    g_sel.clear();
    for (char c : sel)
      if (isalnum((unsigned char)c)) g_sel.push_back((char)toupper((unsigned char)c));
  }
  if (ReadText(CacheW(), text)) {
    std::vector<Country> list;
    std::string fetched;
    Field(text, "fetched", fetched);
    const uint64_t at = (uint64_t)strtoull(fetched.c_str(), nullptr, 10);
    if (ParseJson(text, list) && !list.empty()) {
      g_snap.countries = list;
      g_snap.have = true;
      g_snap.fetchedAt = at;
      const uint64_t now = (uint64_t)time(nullptr);
      g_snap.stale = at > 0 && now > at + kStaleAfterS;
    }
  }
}

}  // namespace

bool ParseJson(const std::string& body, std::vector<Country>& out) {
  out.clear();
  size_t i = 0;
  while (i < body.size()) {
    if (body[i] != '{') {
      i++;
      continue;
    }
    const size_t start = i;
    int depth = 0;
    size_t j = i;
    for (; j < body.size(); j++) {
      if (body[j] == '{') depth++;
      else if (body[j] == '}') {
        depth--;
        if (depth == 0) break;
      }
    }
    if (j >= body.size()) break;
    const std::string obj = body.substr(start, j - start + 1);
    i = j + 1;
    std::string code, name, count;
    if (!Field(obj, "code", code)) continue;
    code = Upper(code);
    if (code.size() != 2) continue;
    bool alpha = true;
    for (char c : code)
      if (!isalpha((unsigned char)c)) alpha = false;
    if (!alpha) continue;
    if (!Field(obj, "relays", count) && !Field(obj, "count", count)) continue;
    const int n = atoi(count.c_str());
    if (n <= 0) continue;  // a country with no relay is not offered
    if (!Field(obj, "name", name) || name.empty()) name = code;
    bool merged = false;
    for (auto& c : out)
      if (c.code == code) {
        c.relays += n;
        merged = true;
      }
    if (!merged) out.push_back(Country{code, name, n});
    if (out.size() >= 400) break;
  }
  SortByName(out);
  return !out.empty();
}

std::string UrlText() {
  std::string url;
  if (!ReadText(UrlW(), url)) return std::string();
  std::string clean;
  for (char c : url)
    if (c != '\r' && c != '\n' && c != ' ') clean.push_back(c);
  return clean;
}

void SetUrl(const std::string& url) { WriteText(UrlW(), url); }

std::string CachePathText() { return Narrow(CacheW()); }

Snapshot Current() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  return g_snap;
}

void RefreshAsync() {
  Load();
  if (g_busy) return;
  if (UrlText().empty()) return;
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
  const std::string url = UrlText();
  if (url.empty()) return false;
  std::string body, err;
  std::vector<Country> list;
  if (HttpGet(url, body, err) && ParseJson(body, list) && !list.empty()) {
    const uint64_t now = (uint64_t)time(nullptr);
    WriteCache(list, now);
    std::lock_guard<std::mutex> lk(g_m);
    g_snap.countries = list;
    g_snap.have = true;
    g_snap.stale = false;
    g_snap.demo = false;
    g_snap.fetchedAt = now;
    return true;
  }
  std::lock_guard<std::mutex> lk(g_m);
  if (g_snap.have) g_snap.stale = true;
  return false;
}

void Tick() {
  Load();
  if (g_busy) return;
  {
    std::lock_guard<std::mutex> lk(g_m);
    if (g_snap.demo) return;
  }
  if (UrlText().empty()) return;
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

int TotalRelays() {
  const Snapshot s = Current();
  int n = 0;
  for (const auto& c : s.countries) n += c.relays;
  return n;
}

void UseDemoList() {
  Load();
  std::lock_guard<std::mutex> lk(g_m);
  g_snap.countries = {
      {"AE", "United Arab Emirates", 2}, {"DE", "Germany", 6}, {"EG", "Egypt", 1},
      {"FR", "France", 4},               {"GB", "United Kingdom", 5}, {"IN", "India", 3},
      {"JP", "Japan", 2},                {"NL", "Netherlands", 4},   {"SG", "Singapore", 3},
      {"TR", "Turkey", 2},               {"US", "United States", 9},
  };
  g_snap.have = true;
  g_snap.stale = false;
  g_snap.demo = true;
  g_snap.fetchedAt = (uint64_t)time(nullptr);
  if (g_sel.empty()) g_sel = "IN";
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
