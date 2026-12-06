#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Keeps the working internet working, whatever the tunnel does.
//
// The rule the user repeats most: starting the VPN must never leave him without
// a connection, and a tunnel that dies must put everything back. So the state
// that can break is snapshotted before a tunnel is touched, checked after, and
// repaired from the snapshot when it is wrong.
namespace netguard {

struct AdapterDns {
  std::string name;
  std::vector<std::string> servers;  // empty = whatever the DHCP server gave
};

struct Snapshot {
  bool valid = false;
  std::vector<std::string> defaultGateways;  // "ifindex gateway" pairs
  std::vector<AdapterDns> dns;
  uint64_t takenAt = 0;
};

Snapshot Take();

// A plain TCP connect to a public resolver: are packets leaving this machine.
bool TcpOk(const char* host, const char* port, int timeoutMs);
// Name resolution plus a TCP connect: the two things a broken route or DNS
// breaks first.
bool InternetOk();
// One HTTPS request through whatever route is current; returns the body, which
// for the ip-echo endpoint is the public address the far end sees.
bool HttpsGet(const std::string& url, std::string& body, int timeoutMs);
std::string PublicIp();

// Puts back what the snapshot had: a default route if none is left, the DNS
// cache, and per-adapter DNS that had fallen back to DHCP. True when the
// connection answers again afterwards. `note` says what was done.
bool Repair(const Snapshot& snapshot, std::string& note);

}  // namespace netguard
