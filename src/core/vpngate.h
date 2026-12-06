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

// A real TCP connect to the relay's host and port: the honest check that the
// relay is reachable from this machine, before anything is committed.
bool Probe(const Relay& relay, int timeoutMs);

}  // namespace vpngate
