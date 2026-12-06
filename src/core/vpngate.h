#pragma once
#include <string>
#include <vector>

// VPNGate (University of Tsukuba) publishes one row per volunteer relay, and
// the last field of each row is a ready-made OpenVPN config. This module owns
// that format: fetch, validate, parse, aggregate by country, and pick a relay.
// It knows nothing about tunnels; vpn.cpp decides how to connect.
namespace vpngate {

// One relay. Only the fields FlowLock uses: Operator and Message are volunteer
// free text and are not even kept.
struct Relay {
  std::string host;
  std::string ip;
  std::string countryCode;  // ISO 3166-1 alpha-2, as published
  std::string countryLong;  // official long name, fallback label only
  std::string config;       // base64 OpenVPN config, as published
  std::string proto;        // "tcp" or "udp", read from the config itself
  int port = 0;             // read from the config itself
  int seq = 0;              // position in the published list, for trying in that order
  int ping = 0;             // 0 = not measured, not dead
  int speed = 0;            // bits per second
  int score = 0;
};

struct Country {
  std::string code;
  std::string name;
  int relays = 0;
};

// The published endpoint. One place to change if it moves.
const char* Endpoint();

// One host that can answer the list. VPNGate publishes its own mirrors at
// https://www.vpngate.net/en/sites.aspx, and the main site is blocked or
// throttled on some home connections (Egypt among them), so the list is tried
// host by host instead of one URL being the only door. The mirrors are plain
// HTTP and change over time: each one below answered the API when it was put
// here, the build probes every one of them, and the one that answers is
// remembered on disk and tried first next time.
struct Source {
  const char* url;    // full URL of the API on that host
  const char* where;  // where it is, for the line the user reads
  bool plainHttp;     // no TLS: the response could be altered on the way
};
const std::vector<Source>& Sources();

// What one attempt at one host did. Every field is what the machine saw, not a
// guess: an error code, an HTTP status, a byte count and how long it took.
struct Attempt {
  std::string url;
  int error = 0;      // WinHTTP/Win32 code, 0 when a response arrived
  int status = 0;     // HTTP status, 0 when there was no response
  size_t bytes = 0;
  long ms = 0;
  bool proxy = false; // tried through the system proxy
  std::string why;    // plain words for this failure ("" when it worked)
};
struct FetchInfo {
  bool ok = false;
  std::string url;                // the host that answered
  bool plainHttp = false;
  std::vector<Attempt> attempts;  // in the order they were tried
  std::string summary;            // one plain sentence about the last failure
};
// Tries the remembered host first, then the rest. `prefer` may be empty.
// `httpsOnly` drops every plain-HTTP mirror: the user's choice, and it means a
// fetch either arrives over TLS or does not happen at all.
bool Fetch(std::string& body, FetchInfo& info, const std::string& prefer,
           bool httpsOnly = false);
// One URL, no fallback: used by the self-test to prove failures are reported.
bool FetchOne(const std::string& url, bool direct, std::string& body, Attempt& attempt);

// HTTPS GET of the endpoint. No token, no query, nothing logged.
bool Fetch(std::string& body);

// Parses a response. False when the response cannot be trusted at all (no
// #HostName header, or not one usable row), which is the caller's signal to
// keep the cached list and mark it stale.
bool Parse(const std::string& body, std::vector<Relay>& out);

// Country rows for the picker: only countries with a relay, name from the
// built-in table, counts summed.
std::vector<Country> Countries(const std::vector<Relay>& relays);

// Label for a country code, falling back to the published long name.
std::string NameForCode(const std::string& code, const std::string& fallback);
// The same country in Arabic, for the Arabic UI. Empty when there is no
// Arabic name for the code yet; the caller falls back to the English label
// rather than inventing one.
std::string NameArabic(const std::string& code);

// Base64 decode of a published config.
bool DecodeConfig(const std::string& b64, std::string& out);

// Best relay in a country: measured relays first (lowest ping), then fastest.
// Null when the country has none.
const Relay* Best(const std::vector<Relay>& relays, const std::string& code);

// True for an address the app is willing to dial: a public IPv4 address. The
// list is data from the network, so it is not allowed to point the app at
// loopback, the LAN, link-local, CGNAT or multicast space.
bool IsPublicIpv4(const std::string& ip);

// A real TCP connect to the relay's host and port: the honest check that the
// relay is reachable from this machine, before anything is committed.
bool Probe(const Relay& relay, int timeoutMs);

}  // namespace vpngate
