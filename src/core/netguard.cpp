#include "core/netguard.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <winhttp.h>

#include <cstdlib>
#include <cstring>
#include <mutex>

#include "util.h"

namespace netguard {
namespace {

#pragma comment(lib, "iphlpapi.lib")

bool RunQuiet(const std::wstring& cmd) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                      nullptr, &si, &pi))
    return false;
  WaitForSingleObject(pi.hProcess, 20000);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return code == 0;
}

}  // namespace

Snapshot Take() {
  Snapshot s;
  s.takenAt = (uint64_t)GetTickCount64();
  // Default routes, so a dead default route can be put back.
  PMIB_IPFORWARDTABLE table = nullptr;
  DWORD size = 0;
  if (GetIpForwardTable(nullptr, &size, TRUE) == ERROR_INSUFFICIENT_BUFFER && size > 0) {
    table = (PMIB_IPFORWARDTABLE)malloc(size);
    if (table && GetIpForwardTable(table, &size, TRUE) == NO_ERROR) {
      for (DWORD i = 0; i < table->dwNumEntries; i++) {
        const MIB_IPFORWARDROW& r = table->table[i];
        if (r.dwForwardDest == 0 && r.dwForwardMask == 0) {
          IN_ADDR gw;
          gw.S_un.S_addr = r.dwForwardNextHop;
          char ip[32] = {0};
          inet_ntop(AF_INET, &gw, ip, sizeof ip);
          s.defaultGateways.push_back(std::to_string((unsigned long)r.dwForwardIfIndex) + " " + ip);
        }
      }
    }
    free(table);
  }
  // Per-adapter DNS, so a resolver left pointing at a dead tunnel can be reset.
  ULONG len = 20000;
  std::vector<BYTE> buf(len);
  ULONG r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_ALL_INTERFACES, nullptr,
                                 (IP_ADAPTER_ADDRESSES*)buf.data(), &len);
  if (r == ERROR_BUFFER_OVERFLOW) {
    buf.resize(len);
    r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_ALL_INTERFACES, nullptr,
                             (IP_ADAPTER_ADDRESSES*)buf.data(), &len);
  }
  if (r == NO_ERROR) {
    for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
      AdapterDns d;
      d.name = Narrow(a->FriendlyName ? a->FriendlyName : L"");
      for (auto* dns = a->FirstDnsServerAddress; dns; dns = dns->Next) {
        if (dns->Address.lpSockaddr && dns->Address.lpSockaddr->sa_family == AF_INET) {
          char ip[32] = {0};
          inet_ntop(AF_INET, &((sockaddr_in*)dns->Address.lpSockaddr)->sin_addr, ip, sizeof ip);
          d.servers.push_back(ip);
        }
      }
      if (!d.name.empty()) s.dns.push_back(d);
    }
  }
  s.valid = true;
  return s;
}

bool TcpOk(const char* host, const char* port, int timeoutMs) {
  static std::once_flag once;
  std::call_once(once, [] {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
  });
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  if (getaddrinfo(host, port, &hints, &res) != 0 || !res) return false;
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
      int err = 0, l = sizeof err;
      getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &l);
      ok = (err == 0);
    }
    closesocket(s);
  }
  freeaddrinfo(res);
  return ok;
}

bool InternetOk() {
  // DNS first: a resolver pointed at a dead tunnel fails here while raw IPs
  // still work, which is the difference between "no internet" and "no names".
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  const bool dns = getaddrinfo("www.google.com", "443", &hints, &res) == 0 && res;
  if (res) freeaddrinfo(res);
  return dns && TcpOk("1.1.1.1", "443", 2500);
}

bool HttpsGet(const std::string& url, std::string& body, int timeoutMs) {
  body.clear();
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256] = {0};
  wchar_t path[1024] = {0};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 255;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 1023;
  if (!WinHttpCrackUrl(Widen(url).c_str(), 0, 0, &uc)) return false;
  HINTERNET ses = WinHttpOpen(L"FlowLock/1.3", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) return false;
  WinHttpSetTimeouts(ses, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
  HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
  if (!con) {
    WinHttpCloseHandle(ses);
    return false;
  }
  const DWORD flags = uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET req = WinHttpOpenRequest(con, L"GET", path[0] ? path : L"/", nullptr,
                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  bool ok = false;
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                                0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
    if (status == 200) {
      char buf[1024];
      DWORD got = 0;
      while (WinHttpReadData(req, buf, sizeof buf, &got) && got > 0) body.append(buf, got);
      ok = true;
    }
  }
  if (req) WinHttpCloseHandle(req);
  WinHttpCloseHandle(con);
  WinHttpCloseHandle(ses);
  return ok;
}

std::string PublicIp() {
  std::string body;
  if (!HttpsGet("https://api.ipify.org", body, 8000)) return std::string();
  while (!body.empty() && (body.back() == '\n' || body.back() == '\r' || body.back() == ' '))
    body.pop_back();
  return body;
}

bool Repair(const Snapshot& snapshot, std::string& note) {
  note.clear();
  bool did = false;
  // 1. A default route. This is the failure the brief names: a bad pushed route
  //    or a killed tunnel leaving no way out at all.
  bool haveDefault = false;
  PMIB_IPFORWARDTABLE table = nullptr;
  DWORD size = 0;
  if (GetIpForwardTable(nullptr, &size, TRUE) == ERROR_INSUFFICIENT_BUFFER && size > 0) {
    table = (PMIB_IPFORWARDTABLE)malloc(size);
    if (table && GetIpForwardTable(table, &size, TRUE) == NO_ERROR) {
      for (DWORD i = 0; i < table->dwNumEntries; i++) {
        const MIB_IPFORWARDROW& r = table->table[i];
        if (r.dwForwardDest == 0 && r.dwForwardMask == 0 &&
            r.dwForwardNextHop != 0)
          haveDefault = true;
      }
    }
    if (table) free(table);
  }
  if (!haveDefault && !snapshot.defaultGateways.empty()) {
    for (const auto& entry : snapshot.defaultGateways) {
      const size_t sp = entry.find(' ');
      if (sp == std::string::npos) continue;
      const DWORD ifIndex = (DWORD)strtoul(entry.substr(0, sp).c_str(), nullptr, 10);
      const std::string gw = entry.substr(sp + 1);
      MIB_IPFORWARDROW row{};
      row.dwForwardDest = 0;
      row.dwForwardMask = 0;
      row.dwForwardPolicy = 0;
      // inet_addr answers INADDR_NONE (255.255.255.255) for anything it cannot
      // parse, which would install a route to a broadcast address. InetPtonA says
      // whether it parsed, so an unreadable gateway is skipped instead.
      if (InetPtonA(AF_INET, gw.c_str(), &row.dwForwardNextHop) != 1) continue;
      row.dwForwardIfIndex = ifIndex;
      row.dwForwardType = MIB_IPROUTE_TYPE_INDIRECT;
      row.dwForwardProto = MIB_IPPROTO_NETMGMT;
      row.dwForwardMetric1 = 0;
      if (CreateIpForwardEntry(&row) == NO_ERROR) {
        note += "default route restored via " + gw + "; ";
        did = true;
      }
    }
  }
  // 2. DNS. A resolver still pointing into a closed tunnel answers nothing.
  RunQuiet(L"ipconfig.exe /flushdns");
  if (!InternetOk()) {
    // 3. Adapters that used DHCP before: hand them back to DHCP, which is what
    //    the snapshot says they were.
    for (const auto& d : snapshot.dns) {
      if (!d.servers.empty()) continue;
      const std::wstring cmd = L"netsh.exe interface ip set dns name=\"" + Widen(d.name) +
                               L"\" source=dhcp";
      if (RunQuiet(cmd)) {
        note += "DNS back to DHCP on " + d.name + "; ";
        did = true;
      }
    }
  }
  for (int i = 0; i < 10; i++) {
    if (InternetOk()) {
      if (note.empty()) note = did ? "connection restored" : "connection was already fine";
      return true;
    }
    Sleep(600);
  }
  note += "connection still not answering";
  return false;
}

}  // namespace netguard
