#include "core/linenet.h"

#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>

#include <map>
#include <string>

namespace linenet {
namespace {

// The per-interface counters Windows keeps. They are 32-bit and wrap, so each
// interface's delta is taken in 32-bit arithmetic (where the wrap cancels) and
// then summed as 64-bit.
std::map<DWORD, DWORD> g_prev;
ULONGLONG g_prevTicks = 0;
double g_bps = -1;

bool VirtualByName(const UCHAR* descr) {
  if (!descr) return false;
  std::string d(reinterpret_cast<const char*>(descr));
  for (auto& c : d) c = (char)tolower((unsigned char)c);
  static const char* kSkip[] = {"tap-", "tap adapter", "openvpn", "wan miniport",
                                "vpn", "loopback", "teredo", "isatap", "pseudo",
                                "wireguard", "wintun", "wstunnel", "talku",
                                "l2tp", "sstp", "pptp", "ikev2", "ras ", "tunnel"};
  for (const char* s : kSkip) {
    if (d.find(s) != std::string::npos) return true;
  }
  return false;
}

}  // namespace

double DownBps() {
  const ULONGLONG now = GetTickCount64();

  DWORD size = 0;
  if (GetIfTable(nullptr, &size, FALSE) != ERROR_INSUFFICIENT_BUFFER || size == 0) {
    g_bps = -1;
    return g_bps;
  }
  std::map<DWORD, DWORD> cur;
  {
    std::wstring buf;
    buf.resize(size);
    MIB_IFTABLE* t = reinterpret_cast<MIB_IFTABLE*>(&buf[0]);
    if (GetIfTable(t, &size, FALSE) != NO_ERROR) {
      g_bps = -1;
      return g_bps;
    }
    for (DWORD i = 0; i < t->dwNumEntries; ++i) {
      const MIB_IFROW& r = t->table[i];
      if (r.dwType == MIB_IF_TYPE_LOOPBACK || r.dwType == IF_TYPE_TUNNEL) continue;
      if (r.dwOperStatus != MIB_IF_OPER_STATUS_CONNECTED) continue;
      if (VirtualByName(r.bDescr)) continue;
      cur[r.dwIndex] = r.dwInOctets;
    }
  }

  if (g_prevTicks != 0 && now > g_prevTicks && !cur.empty()) {
    unsigned long long delta = 0;
    for (const auto& kv : cur) {
      auto it = g_prev.find(kv.first);
      if (it == g_prev.end()) continue;  // new interface: no baseline yet
      delta += (DWORD)(kv.second - it->second);  // wrap-safe
    }
    g_bps = (double)delta * 1000.0 / (double)(now - g_prevTicks);
  }
  g_prev = cur;
  g_prevTicks = now;
  return g_bps;
}

}  // namespace linenet
