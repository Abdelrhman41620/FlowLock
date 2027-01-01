#include "core/vpngate.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

// After the Windows headers: this pulls in the relay types, and the winsock
// headers have to come first.
#include "core/relays.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "util.h"

namespace vpngate {
namespace {

std::string Trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
  return s.substr(a, b - a);
}

bool IsUpper2(const std::string& s) {
  return s.size() == 2 && isalpha((unsigned char)s[0]) && isalpha((unsigned char)s[1]) &&
         isupper((unsigned char)s[0]) && isupper((unsigned char)s[1]);
}

bool IsIpv4(const std::string& s) {
  int parts = 0;
  size_t i = 0;
  while (i < s.size()) {
    int digits = 0, value = 0;
    while (i < s.size() && isdigit((unsigned char)s[i])) {
      value = value * 10 + (s[i] - '0');
      digits++;
      i++;
    }
    if (digits == 0 || digits > 3 || value > 255) return false;
    parts++;
    if (i < s.size()) {
      if (s[i] != '.') return false;
      i++;
    }
  }
  return parts == 4;
}

// Public means: not loopback, not RFC1918, not link-local, not CGNAT, not
// multicast or reserved. A relay list that says 127.0.0.1 or 192.168.1.1 is
// either broken or trying to make this app touch something on his own machine.
bool IsPublicIpv4Impl(const std::string& ip) {
  int part[4] = {0, 0, 0, 0};
  int n = 0;
  size_t i = 0;
  while (i < ip.size() && n < 4) {
    int v = 0, d = 0;
    while (i < ip.size() && isdigit((unsigned char)ip[i])) {
      v = v * 10 + (ip[i] - '0');
      d++;
      i++;
    }
    if (d == 0) return false;
    part[n++] = v;
    if (i < ip.size()) {
      if (ip[i] != '.') return false;
      i++;
    }
  }
  if (n != 4) return false;
  const int a = part[0], b = part[1];
  if (a == 0 || a == 10 || a == 127) return false;
  if (a == 169 && b == 254) return false;
  if (a == 172 && b >= 16 && b <= 31) return false;
  if (a == 192 && b == 168) return false;
  if (a == 100 && b >= 64 && b <= 127) return false;
  if (a == 192 && b == 0 && part[2] == 0) return false;
  if (a == 198 && (b == 18 || b == 19)) return false;
  if (a >= 224) return false;  // multicast and reserved
  return true;
}

void SplitComma(const std::string& line, std::vector<std::string>& out) {
  out.clear();
  size_t start = 0;
  for (size_t i = 0; i <= line.size(); i++) {
    if (i == line.size() || line[i] == ',') {
      out.push_back(line.substr(start, i - start));
      start = i + 1;
    }
  }
}

// Code -> short label for the dropdown. CountryShort is the stable key; the
// published long name is the fallback, and it is wrong for a menu ("Korea
// Republic of", "Viet Nam").
struct NameRow {
  const char* code;
  const char* name;
};
const NameRow kNames[] = {
    {"JP", "Japan"},          {"KR", "Korea"},        {"RU", "Russia"},      {"US", "United States"},
    {"GB", "United Kingdom"}, {"UA", "Ukraine"},      {"VN", "Vietnam"},     {"TH", "Thailand"},
    {"EC", "Ecuador"},        {"CA", "Canada"},       {"GD", "Grenada"},     {"IN", "India"},
    {"NL", "Netherlands"},    {"DE", "Germany"},      {"FR", "France"},      {"IT", "Italy"},
    {"ES", "Spain"},          {"SE", "Sweden"},       {"NO", "Norway"},      {"FI", "Finland"},
    {"DK", "Denmark"},        {"PL", "Poland"},       {"CZ", "Czechia"},     {"AT", "Austria"},
    {"CH", "Switzerland"},    {"BE", "Belgium"},      {"IE", "Ireland"},     {"PT", "Portugal"},
    {"RO", "Romania"},        {"BG", "Bulgaria"},     {"HU", "Hungary"},     {"GR", "Greece"},
    {"TR", "Turkey"},         {"IL", "Israel"},       {"AE", "UAE"},         {"SA", "Saudi Arabia"},
    {"EG", "Egypt"},          {"ZA", "South Africa"}, {"NG", "Nigeria"},     {"KE", "Kenya"},
    {"BR", "Brazil"},         {"AR", "Argentina"},    {"CL", "Chile"},       {"MX", "Mexico"},
    {"AU", "Australia"},      {"NZ", "New Zealand"},  {"SG", "Singapore"},   {"MY", "Malaysia"},
    {"ID", "Indonesia"},      {"PH", "Philippines"},  {"HK", "Hong Kong"},   {"TW", "Taiwan"},
    {"CN", "China"},          {"PK", "Pakistan"},     {"BD", "Bangladesh"},  {"LK", "Sri Lanka"},
    {"KZ", "Kazakhstan"},     {"AM", "Armenia"},      {"GE", "Georgia"},     {"MD", "Moldova"},
    {"LT", "Lithuania"},      {"LV", "Latvia"},       {"EE", "Estonia"},     {"SK", "Slovakia"},
    {"SI", "Slovenia"},       {"HR", "Croatia"},      {"RS", "Serbia"},      {"MK", "North Macedonia"},
    {"AL", "Albania"},        {"BA", "Bosnia"},       {"ME", "Montenegro"},  {"CY", "Cyprus"},
    {"MT", "Malta"},          {"IS", "Iceland"},      {"LU", "Luxembourg"},  {"MC", "Monaco"},
    {"CO", "Colombia"},       {"PE", "Peru"},         {"UY", "Uruguay"},     {"PY", "Paraguay"},
    {"BO", "Bolivia"},        {"CR", "Costa Rica"},   {"PA", "Panama"},      {"DO", "Dominican Republic"},
    {"GT", "Guatemala"},      {"SV", "El Salvador"},  {"HN", "Honduras"},    {"NI", "Nicaragua"},
    {"BZ", "Belize"},         {"BB", "Barbados"},     {"TT", "Trinidad and Tobago"}, {"JM", "Jamaica"},
    {"BS", "Bahamas"},        {"PR", "Puerto Rico"},  {"CW", "Curacao"},     {"AW", "Aruba"},
    {"BQ", "Bonaire"},        {"SX", "Sint Maarten"}, {"KN", "Saint Kitts"}, {"LC", "Saint Lucia"},
    {"VC", "Saint Vincent"},  {"DM", "Dominica"},     {"AG", "Antigua"},     {"KY", "Cayman Islands"},
    {"BM", "Bermuda"},        {"GL", "Greenland"},    {"MA", "Morocco"},     {"DZ", "Algeria"},
    {"TN", "Tunisia"},        {"LY", "Libya"},        {"JO", "Jordan"},      {"LB", "Lebanon"},
    {"KW", "Kuwait"},         {"QA", "Qatar"},        {"BH", "Bahrain"},     {"OM", "Oman"},
    {"IQ", "Iraq"},           {"IR", "Iran"},         {"AF", "Afghanistan"}, {"NP", "Nepal"},
    {"MM", "Myanmar"},        {"KH", "Cambodia"},     {"LA", "Laos"},        {"MN", "Mongolia"},
    {"UZ", "Uzbekistan"},     {"KG", "Kyrgyzstan"},   {"TJ", "Tajikistan"},  {"AZ", "Azerbaijan"},
    {"BY", "Belarus"},        {"MO", "Macao"},        {"BN", "Brunei"},      {"MV", "Maldives"},
    {"FJ", "Fiji"},           {"PG", "Papua New Guinea"}, {"GU", "Guam"},    {"VU", "Vanuatu"},
    {"WS", "Samoa"},          {"TO", "Tonga"},        {"SN", "Senegal"},     {"CI", "Cote d'Ivoire"},
    {"GH", "Ghana"},          {"CM", "Cameroon"},     {"UG", "Uganda"},      {"TZ", "Tanzania"},
    {"ZW", "Zimbabwe"},       {"ZM", "Zambia"},       {"MZ", "Mozambique"},  {"AO", "Angola"},
    {"NA", "Namibia"},        {"BW", "Botswana"},     {"MU", "Mauritius"},   {"MG", "Madagascar"},
    {"RW", "Rwanda"},         {"ET", "Ethiopia"},     {"SD", "Sudan"},       {"SO", "Somalia"},
};

// Where a published config says to connect. Read from the config, never
// assumed: ports are random and both protocols are in use.
void ReadProtoPort(const std::string& cfg, Relay& relay) {
  size_t i = 0;
  while (i < cfg.size()) {
    size_t end = cfg.find('\n', i);
    if (end == std::string::npos) end = cfg.size();
    const std::string line = Trim(cfg.substr(i, end - i));
    i = end + 1;
    std::string low;
    low.reserve(line.size());
    for (char c : line) low.push_back((char)tolower((unsigned char)c));
    if (low.rfind("remote ", 0) == 0) {
      // remote <host> <port> [proto]
      std::string rest = Trim(line.substr(7));
      std::vector<std::string> tok;
      size_t start = 0;
      for (size_t k = 0; k <= rest.size(); k++) {
        if (k == rest.size() || rest[k] == ' ' || rest[k] == '\t') {
          if (k > start) tok.push_back(rest.substr(start, k - start));
          start = k + 1;
        }
      }
      if (tok.size() >= 2) relay.port = atoi(tok[1].c_str());
      if (tok.size() >= 3) {
        std::string p = tok[2];
        for (auto& c : p) c = (char)tolower((unsigned char)c);
        if (p == "tcp" || p == "udp") relay.proto = p;
      }
    } else if (low.rfind("proto ", 0) == 0) {
      std::string p = Trim(low.substr(6));
      if (p == "tcp" || p == "udp") relay.proto = p;
    }
  }
  if (relay.port <= 0 || relay.port > 65535) relay.port = 1194;
  if (relay.proto.empty()) relay.proto = "udp";
}

}  // namespace

const char* Endpoint() { return "https://www.vpngate.net/api/iphone/"; }

bool IsPublicIpv4(const std::string& ip) { return IsPublicIpv4Impl(ip); }

// Where else the same CSV can be had. The main site is HTTPS; the mirrors are
// plain HTTP on non-standard ports, as the sites page publishes them, so they
// are the fallback and not the first choice. Every entry here answered
// /api/iphone/ with the #HostName header when it was added, and the build
// probes each one so a dead mirror shows up as a test line, not as his problem.
const std::vector<Source>& Sources() {
  static const std::vector<Source> kSources = {
      {"https://www.vpngate.net/api/iphone/", "vpngate.net", false},
      {"http://119.201.132.108:24987/api/iphone/", "mirror, Korea", true},
      {"http://153.226.56.61:6330/api/iphone/", "mirror, Japan", true},
      {"http://182.171.9.34:10860/api/iphone/", "mirror, Japan", true},
      {"http://223.204.196.223:14727/api/iphone/", "mirror, Thailand", true},
      {"http://p13268029-ipxg46101marunouchi.tokyo.ocn.ne.jp:17080/api/iphone/",
       "mirror, Japan", true},
  };
  return kSources;
}

// WinHTTP codes, in words a user can act on.
std::string WhyFor(int code) {
  switch (code) {
    case 0: return "no reason given by Windows";
    case ERROR_WINHTTP_TIMEOUT: return "timed out";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "the name did not resolve (DNS)";
    case ERROR_WINHTTP_CANNOT_CONNECT: return "could not connect";
    case ERROR_WINHTTP_CONNECTION_ERROR: return "the connection was reset";
    case ERROR_WINHTTP_SECURE_FAILURE: return "the certificate was not accepted";
    case ERROR_WINHTTP_INVALID_SERVER_RESPONSE: return "the server sent no usable answer";
    case ERROR_WINHTTP_OPERATION_CANCELLED: return "cancelled";
    default: return "Windows error " + std::to_string(code);
  }
}

bool FetchOne(const std::string& url, bool direct, std::string& body, Attempt& a) {
  body.clear();
  a = Attempt();
  a.url = url;
  a.proxy = !direct;
  const uint64_t t0 = GetTickCount64();
  auto done = [&](bool ok) {
    a.ms = (long)(GetTickCount64() - t0);
    a.bytes = body.size();
    if (!ok && a.why.empty()) a.why = WhyFor(a.error);
    return ok;
  };
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256] = {0};
  wchar_t path[1024] = {0};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 255;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 1023;
  if (!WinHttpCrackUrl(Widen(url).c_str(), 0, 0, &uc)) {
    a.why = "the address could not be read";
    return done(false);
  }
  HINTERNET ses = WinHttpOpen(
      L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) FlowLock/1.4",
      direct ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) {
    a.error = (int)GetLastError();
    return done(false);
  }
  // Short enough that a dead host does not hold the tab: a mirror that does not
  // answer in eight seconds is not the one to use.
  WinHttpSetTimeouts(ses, 8000, 8000, 10000, 20000);
  HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
  if (!con) {
    a.error = (int)GetLastError();
    WinHttpCloseHandle(ses);
    return done(false);
  }
  const DWORD flags = uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET req = WinHttpOpenRequest(con, L"GET", path[0] ? path : L"/", nullptr,
                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  bool ok = false;
  if (!req) {
    a.error = (int)GetLastError();
  } else {
    const wchar_t* hdrs = L"Accept: */*\r\nAccept-Language: en\r\n";
    if (!WinHttpSendRequest(req, hdrs, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
      a.error = (int)GetLastError();
    } else if (!WinHttpReceiveResponse(req, nullptr)) {
      a.error = (int)GetLastError();
    } else {
      DWORD status = 0, len = sizeof status;
      WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
      a.status = (int)status;
      if (status == 200) {
        char buf[8192];
        DWORD got = 0;
        while (WinHttpReadData(req, buf, sizeof buf, &got) && got > 0) {
          body.append(buf, got);
          if (body.size() > 4 * 1024 * 1024) break;
        }
        ok = !body.empty();
        if (!ok) a.why = "the answer was empty";
      } else {
        a.why = "HTTP " + std::to_string((int)status);
      }
    }
  }
  if (req) WinHttpCloseHandle(req);
  WinHttpCloseHandle(con);
  WinHttpCloseHandle(ses);
  return done(ok);
}

bool Fetch(std::string& body, FetchInfo& info, const std::string& prefer, bool httpsOnly) {
  info = FetchInfo();
  std::vector<const Source*> order;
  for (const auto& src : Sources()) {
    if (httpsOnly && src.plainHttp) continue;
    if (prefer == src.url) order.insert(order.begin(), &src);
  }
  for (const auto& src : Sources()) {
    if (httpsOnly && src.plainHttp) continue;
    if (prefer != src.url) order.push_back(&src);
  }
  if (order.empty()) {
    info.summary = "no HTTPS address to try (the mirrors are plain HTTP)";
    return false;
  }
  for (const Source* src : order) {
    for (int pass = 0; pass < 2; pass++) {
      const bool direct = pass == 1;
      Attempt a;
      if (FetchOne(src->url, direct, body, a)) {
        info.ok = true;
        info.url = src->url;
        info.plainHttp = src->plainHttp;
        info.attempts.push_back(a);
        return true;
      }
      info.attempts.push_back(a);
      // A proxy that is set but broken is common on home PCs (antivirus and
      // "internet accelerators" install one). One direct retry per host tells
      // the two apart without guessing.
      if (a.status != 0) break;  // the server answered; a proxy is not the issue
    }
  }
  if (info.attempts.empty()) {
    info.summary = "no address was tried";
    return false;
  }
  const Attempt& last = info.attempts.back();
  const std::string why = last.why.empty() ? "no answer" : last.why;
  info.summary = "tried " + std::to_string(info.attempts.size()) + " addresses, last " +
                 last.url + ": " + why;
  return false;
}

bool Fetch(std::string& body) {
  FetchInfo info;
  return Fetch(body, info, std::string());
}

bool DecodeConfig(const std::string& b64, std::string& out) {
  out.clear();
  if (b64.size() < 32) return false;
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
  };
  int acc = 0, bits = 0;
  for (char c : b64) {
    if (c == '=' ) break;
    if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
    const int v = val(c);
    if (v < 0) return false;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back((char)((acc >> bits) & 0xFF));
    }
    if (out.size() > 256 * 1024) break;
  }
  return !out.empty();
}

bool Parse(const std::string& body, std::vector<Relay>& out) {
  out.clear();
  // The header is the only thing that says this is really VPNGate's CSV and not
  // an error page or an empty body.
  size_t pos = body.find("#HostName");
  if (pos == std::string::npos) return false;
  const size_t lineEnd = body.find('\n', pos);
  if (lineEnd == std::string::npos) return false;
  pos = lineEnd + 1;

  std::vector<std::string> tok;
  std::vector<Relay> rows;
  while (pos < body.size()) {
    size_t end = body.find('\n', pos);
    if (end == std::string::npos) end = body.size();
    const std::string line = Trim(body.substr(pos, end - pos));
    pos = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == '*') continue;
    SplitComma(line, tok);
    if (tok.size() < 15) continue;
    // Parse from both ends: the head fields are fixed and the config is the last
    // field, so a comma inside CountryLong or Message cannot shift the columns
    // that matter.
    Relay r;
    r.host = Trim(tok[0]);
    r.ip = Trim(tok[1]);
    // Only a public address is dialled. A list that names loopback, the LAN,
    // link-local or CGNAT space is refused here rather than at connect time.
    if (r.host.empty() || !IsIpv4(r.ip) || !IsPublicIpv4Impl(r.ip)) continue;
    r.score = atoi(Trim(tok[2]).c_str());
    r.ping = atoi(Trim(tok[3]).c_str());
    r.speed = atoi(Trim(tok[4]).c_str());
    // CountryShort is a two-letter code sitting a known distance from the end:
    // after it come Sessions, Uptime, TotalUsers, TotalTraffic, LogType,
    // Operator, Message, Config.
    int codeAt = -1;
    for (int i = 5; i < (int)tok.size() - 8; i++) {
      if (IsUpper2(Trim(tok[i]))) {
        codeAt = i;
        break;
      }
    }
    if (codeAt < 0) continue;
    r.countryCode = Trim(tok[codeAt]);
    std::string longName;
    for (int i = 5; i < codeAt; i++) {
      if (i > 5) longName += ",";
      longName += tok[i];
    }
    r.countryLong = Trim(longName);
    r.config = Trim(tok.back());
    std::string cfg;
    if (r.config.empty() || !DecodeConfig(r.config, cfg)) continue;
    if (cfg.find("remote ") == std::string::npos) continue;
    ReadProtoPort(cfg, r);
    r.seq = (int)rows.size();
    rows.push_back(r);
  }

  // Dedupe by IP, then by host name: the same machine is listed once.
  std::vector<std::string> seenIp, seenHost;
  for (auto& r : rows) {
    bool dup = false;
    for (const auto& ip : seenIp)
      if (ip == r.ip) dup = true;
    if (!dup)
      for (const auto& h : seenHost)
        if (h == r.host) dup = true;
    if (dup) continue;
    seenIp.push_back(r.ip);
    seenHost.push_back(r.host);
    out.push_back(r);
  }

  // Measured relays first (lowest ping), then fastest; ping 0 means not
  // measured, so those sort last rather than disappearing.
  std::sort(out.begin(), out.end(), [](const Relay& a, const Relay& b) {
    const bool am = a.ping > 0, bm = b.ping > 0;
    if (am != bm) return am;
    if (am && a.ping != b.ping) return a.ping < b.ping;
    return a.speed > b.speed;
  });
  return !out.empty();
}

// The Arabic label for a code, logical order (the UI shapes it). Kept next to
// the English table so a code that is missing here is easy to spot.
const NameRow kNamesAr[] = {
    {"JP", "اليابان"},        {"KR", "كوريا"},         {"RU", "روسيا"},        {"US", "الولايات المتحدة"},
    {"GB", "المملكة المتحدة"}, {"UA", "أوكرانيا"},      {"VN", "فيتنام"},       {"TH", "تايلاند"},
    {"EC", "الإكوادور"},      {"CA", "كندا"},          {"IN", "الهند"},        {"NL", "هولندا"},
    {"DE", "ألمانيا"},        {"FR", "فرنسا"},         {"IT", "إيطاليا"},      {"ES", "إسبانيا"},
    {"SE", "السويد"},         {"NO", "النرويج"},       {"FI", "فنلندا"},       {"DK", "الدنمارك"},
    {"PL", "بولندا"},         {"CZ", "التشيك"},        {"AT", "النمسا"},       {"CH", "سويسرا"},
    {"BE", "بلجيكا"},         {"IE", "أيرلندا"},       {"PT", "البرتغال"},     {"RO", "رومانيا"},
    {"BG", "بلغاريا"},        {"HU", "المجر"},         {"GR", "اليونان"},      {"TR", "تركيا"},
    {"IL", "إسرائيل"},        {"AE", "الإمارات"},      {"SA", "السعودية"},     {"EG", "مصر"},
    {"ZA", "جنوب أفريقيا"},   {"NG", "نيجيريا"},       {"KE", "كينيا"},        {"BR", "البرازيل"},
    {"AR", "الأرجنتين"},      {"CL", "تشيلي"},         {"MX", "المكسيك"},      {"AU", "أستراليا"},
    {"NZ", "نيوزيلندا"},      {"SG", "سنغافورة"},      {"MY", "ماليزيا"},      {"ID", "إندونيسيا"},
    {"PH", "الفلبين"},        {"HK", "هونج كونج"},     {"TW", "تايوان"},       {"CN", "الصين"},
    {"PK", "باكستان"},        {"BD", "بنجلاديش"},      {"LK", "سريلانكا"},     {"KZ", "كازاخستان"},
    {"AM", "أرمينيا"},        {"GE", "جورجيا"},        {"MD", "مولدوفا"},      {"LT", "ليتوانيا"},
    {"LV", "لاتفيا"},         {"EE", "إستونيا"},       {"SK", "سلوفاكيا"},     {"SI", "سلوفينيا"},
    {"HR", "كرواتيا"},        {"RS", "صربيا"},         {"CY", "قبرص"},         {"MT", "مالطا"},
    {"IS", "آيسلندا"},        {"LU", "لوكسمبورغ"},     {"CO", "كولومبيا"},     {"PE", "بيرو"},
    {"UY", "أوروجواي"},       {"PY", "باراجواي"},      {"BO", "بوليفيا"},      {"CR", "كوستاريكا"},
    {"PA", "بنما"},           {"DO", "الدومينيكان"},   {"GT", "جواتيمالا"},    {"JM", "جامايكا"},
    {"TT", "ترينيداد وتوباجو"}, {"BS", "الباهاما"},    {"PR", "بورتوريكو"},    {"MA", "المغرب"},
    {"DZ", "الجزائر"},        {"TN", "تونس"},          {"LY", "ليبيا"},        {"JO", "الأردن"},
    {"LB", "لبنان"},          {"KW", "الكويت"},        {"QA", "قطر"},          {"BH", "البحرين"},
    {"OM", "عمان"},           {"IQ", "العراق"},        {"IR", "إيران"},        {"NP", "نيبال"},
    {"MM", "ميانمار"},        {"KH", "كمبوديا"},       {"LA", "لاوس"},         {"MN", "منغوليا"},
    {"UZ", "أوزبكستان"},      {"KG", "قيرغيزستان"},    {"AZ", "أذربيجان"},     {"BY", "بيلاروسيا"},
    {"SN", "السنغال"},        {"CI", "ساحل العاج"},    {"GH", "غانا"},         {"CM", "الكاميرون"},
    {"UG", "أوغندا"},         {"TZ", "تنزانيا"},       {"ZW", "زيمبابوي"},     {"ZM", "زامبيا"},
    {"MZ", "موزمبيق"},        {"AO", "أنجولا"},        {"NA", "ناميبيا"},      {"ET", "إثيوبيا"},
    {"SD", "السودان"},        {"SO", "الصومال"},       {"MU", "موريشيوس"},     {"MG", "مدغشقر"},
};

std::string NameArabic(const std::string& code) {
  for (const auto& n : kNamesAr)
    if (code == n.code) return n.name;
  return std::string();
}

std::string NameForCode(const std::string& code, const std::string& fallback) {
  for (const auto& n : kNames)
    if (code == n.code) return n.name;
  return fallback.empty() ? code : fallback;
}

std::vector<Country> Countries(const std::vector<Relay>& relays) {
  std::vector<Country> out;
  for (const auto& r : relays) {
    bool found = false;
    for (auto& c : out)
      if (c.code == r.countryCode) {
        c.relays++;
        found = true;
        break;
      }
    if (!found) out.push_back(Country{r.countryCode, NameForCode(r.countryCode, r.countryLong), 1});
  }
  std::sort(out.begin(), out.end(),
            [](const Country& a, const Country& b) { return a.name < b.name; });
  return out;
}

const Relay* Best(const std::vector<Relay>& relays, const std::string& code) {
  const Relay* best = nullptr;
  for (const auto& r : relays) {
    if (r.countryCode != code || r.config.empty()) continue;
    if (!best) {
      best = &r;
      continue;
    }
    const bool am = best->ping > 0, bm = r.ping > 0;
    if (bm && !am) best = &r;
    else if (bm == am && bm && r.ping < best->ping) best = &r;
    else if (bm == am && !bm && r.speed > best->speed) best = &r;
  }
  return best;
}

bool Probe(const Relay& relay, int timeoutMs) {
  // A relay probe is a real TCP connection to a volunteer machine. If one shows
  // up in a run that should not have any, this line is what names it.
  relays::Note("relay-probe " + relay.ip + ":" + std::to_string(relay.port > 0 ? relay.port : 1194));
  static std::once_flag once;
  std::call_once(once, [] {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
  });
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  const std::string port = std::to_string(relay.port > 0 ? relay.port : 1194);
  if (getaddrinfo(relay.ip.c_str(), port.c_str(), &hints, &res) != 0 || !res) return false;
  bool ok = false;
  SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (s != INVALID_SOCKET) {
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    connect(s, res->ai_addr, (int)res->ai_addrlen);
    fd_set wf, ef;
    FD_ZERO(&wf);
    FD_SET(s, &wf);
    FD_ZERO(&ef);
    FD_SET(s, &ef);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    const int sel = select(0, nullptr, &wf, &ef, &tv);
    if (sel > 0 && FD_ISSET(s, &wf)) {
      int err = 0, len = sizeof err;
      getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
      ok = (err == 0);
    }
    closesocket(s);
  }
  freeaddrinfo(res);
  return ok;
}

}  // namespace vpngate
