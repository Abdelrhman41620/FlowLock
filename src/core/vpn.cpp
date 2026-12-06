#include "core/vpn.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shellapi.h>

#include <cctype>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vpn {
namespace {

std::mutex g_m;
State g_state = State::NoProvider;
std::string g_loc = "india";
std::string g_errKey;
std::thread g_worker;
std::atomic<bool> g_cancel{false};
std::atomic<bool> g_busy{false};

// Exits the interface offers. Labels live in i18n so both languages read the
// same picker.
const std::vector<Location> kLocations = {{"india", "vpn_india"}};

// Where the tunnel is probed. A plain TCP connect to a public resolver is the
// cheapest honest test of "are packets actually leaving this machine".
const char* kProbeHost = "1.1.1.1";
const char* kProbePort = "443";

std::wstring Widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
  return w;
}

std::wstring VpnDir() {
  wchar_t buf[MAX_PATH] = {0};
  DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return std::wstring();
  return std::wstring(buf) + L"\\FlowLock\\vpn";
}

// The tunnel service name WireGuard registers. Kept stable per exit so a
// leftover tunnel from a crash is recognised and cleaned instead of duplicated.
std::wstring TunnelNameFor(const std::string& id) {
  std::string cap = id;
  if (!cap.empty()) cap[0] = (char)toupper((unsigned char)cap[0]);
  return L"FlowLock-" + Widen(cap);
}

std::wstring WireGuardExe() {
  std::vector<std::wstring> cands;
  wchar_t pf[MAX_PATH] = {0};
  if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH))
    cands.push_back(std::wstring(pf) + L"\\WireGuard\\wireguard.exe");
  if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf, MAX_PATH))
    cands.push_back(std::wstring(pf) + L"\\WireGuard\\wireguard.exe");
  wchar_t exe[MAX_PATH] = {0};
  if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) {
    std::wstring p(exe);
    size_t slash = p.find_last_of(L'\\');
    if (slash != std::wstring::npos) cands.push_back(p.substr(0, slash + 1) + L"wireguard.exe");
  }
  for (const auto& c : cands)
    if (GetFileAttributesW(c.c_str()) != INVALID_FILE_ATTRIBUTES) return c;
  return std::wstring();
}

bool ReadTextFile(const std::wstring& path, std::string& out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  char buf[4096];
  DWORD got = 0;
  out.clear();
  while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) {
    out.append(buf, got);
    if (out.size() > 64 * 1024) break;  // a .conf is never this big
  }
  CloseHandle(h);
  return !out.empty();
}

// A .conf is usable when it actually holds a key and a peer to talk to. This
// is deliberately shallow: WireGuard itself validates the rest on install.
bool ConfUsableNow(const std::string& id, std::string& why) {
  std::string text;
  if (!ReadTextFile(ConfPathFor(id), text)) {
    why = "no .conf";
    return false;
  }
  auto has = [&](const char* k) { return text.find(k) != std::string::npos; };
  if (!has("[Interface]") || !has("PrivateKey")) {
    why = "no [Interface] PrivateKey";
    return false;
  }
  if (!has("[Peer]") || !has("Endpoint") || !has("AllowedIPs")) {
    why = "no [Peer] Endpoint/AllowedIPs";
    return false;
  }
  why.clear();
  return true;
}

bool RunTool(const std::wstring& exe, const std::wstring& args, DWORD* exitCode) {
  std::wstring cmd = L"\"" + exe + L"\" " + args;
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                      &si, &pi))
    return false;
  DWORD waited = WaitForSingleObject(pi.hProcess, 60000);
  if (exitCode) {
    DWORD c = (DWORD)-1;
    GetExitCodeProcess(pi.hProcess, &c);
    *exitCode = c;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return waited == WAIT_OBJECT_0;
}

// Is the tunnel adapter present and up? WireGuard names the adapter after the
// tunnel, so this is the cheapest way to see the tunnel actually exists.
bool TunnelUp(const std::wstring& name) {
  ULONG size = 15000;
  std::vector<BYTE> buf(size);
  ULONG r = GetAdaptersAddresses(
      AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
      (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
  if (r == ERROR_BUFFER_OVERFLOW) {
    buf.resize(size);
    r = GetAdaptersAddresses(
        AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
        (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
  }
  if (r != NO_ERROR) return false;
  for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
    if (a->FriendlyName && _wcsicmp(a->FriendlyName, name.c_str()) == 0 &&
        a->OperStatus == IfOperStatusUp)
      return true;
  }
  return false;
}

// One TCP connect with a hard timeout. True means packets really leave this
// machine and something answers.
bool TcpProbe(const char* host, const char* port, int timeoutMs) {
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
    int sel = select(0, nullptr, &wf, &ef, &tv);
    if (sel > 0 && FD_ISSET(s, &wf)) {
      int err = 0;
      int len = sizeof err;
      getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
      ok = (err == 0);
    }
    closesocket(s);
  }
  freeaddrinfo(res);
  return ok;
}

// Waits for the normal connection to answer again. This is what lets the app
// say "your internet is back" instead of assuming it.
bool WaitForNet(int tries) {
  for (int i = 0; i < tries; i++) {
    if (TcpProbe(kProbeHost, kProbePort, 1200)) return true;
    Sleep(500);
  }
  return false;
}

void Teardown(const std::wstring& wg, const std::wstring& tunnel) {
  if (wg.empty()) return;
  DWORD code = 0;
  RunTool(wg, L"/uninstalltunnelservice \"" + tunnel + L"\"", &code);
}

void SetState(State s, const char* errKey) {
  std::lock_guard<std::mutex> lk(g_m);
  g_state = s;
  g_errKey = errKey ? errKey : "";
}

// The connect path. Order matters:
//   1. nothing is touched until the .conf and WireGuard are both there;
//   2. the tunnel is brought up, which is the only step that moves traffic;
//   3. it only counts as connected when packets actually pass;
//   4. if they never do, the tunnel is removed again, which puts the normal
//      route back, and the tab says so.
// There is no kill switch anywhere: FlowLock never blocks traffic outside the
// tunnel, so a dead tunnel always falls back to the ordinary connection.
void ConnectWorker() {
  g_busy = true;
  std::string loc;
  {
    std::lock_guard<std::mutex> lk(g_m);
    loc = g_loc;
  }
  const std::wstring wg = WireGuardExe();
  const std::wstring tunnel = TunnelNameFor(loc);
  const std::wstring conf = ConfPathFor(loc);
  if (wg.empty()) {
    SetState(State::Error, "vpn_e_nowg");
    g_busy = false;
    return;
  }
  // A leftover tunnel from an earlier crash is reused rather than duplicated.
  if (!TunnelUp(tunnel)) {
    DWORD code = 0;
    if (!RunTool(wg, L"/installtunnelservice \"" + conf + L"\"", &code)) {
      SetState(State::Error, "vpn_e_install");
      g_busy = false;
      return;
    }
  }
  if (g_cancel) {
    Teardown(wg, tunnel);
    WaitForNet(12);
    SetState(State::Ready, "");
    g_busy = false;
    return;
  }
  bool alive = false;
  for (int i = 0; i < 16; i++) {
    Sleep(500);
    if (g_cancel) break;
    if (TunnelUp(tunnel) && TcpProbe(kProbeHost, kProbePort, 1200)) {
      alive = true;
      break;
    }
  }
  if (g_cancel) {
    Teardown(wg, tunnel);
    WaitForNet(12);
    SetState(State::Ready, "");
    g_busy = false;
    return;
  }
  if (!alive) {
    Teardown(wg, tunnel);
    const bool back = WaitForNet(16);
    SetState(State::Error, back ? "vpn_e_tunnel" : "vpn_e_route");
    g_busy = false;
    return;
  }
  SetState(State::Connected, "");
  g_busy = false;
}

void DisconnectWorker() {
  g_busy = true;
  std::string loc;
  {
    std::lock_guard<std::mutex> lk(g_m);
    loc = g_loc;
  }
  const std::wstring wg = WireGuardExe();
  if (!wg.empty()) Teardown(wg, TunnelNameFor(loc));
  const bool back = WaitForNet(16);
  SetState(back ? State::Ready : State::Error, back ? "" : "vpn_e_route");
  g_busy = false;
}

}  // namespace

const std::vector<Location>& Locations() { return kLocations; }

std::wstring ConfPathFor(const std::string& locationId) {
  std::wstring d = VpnDir();
  if (d.empty()) return std::wstring();
  return d + L"\\" + Widen(locationId) + L".conf";
}

std::string ConfPathText(const std::string& locationId) {
  const std::wstring p = ConfPathFor(locationId);
  if (p.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, p.c_str(), (int)p.size(), nullptr, 0, nullptr, nullptr);
  std::string s((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, p.c_str(), (int)p.size(), s.data(), n, nullptr, nullptr);
  return s;
}

void OpenConfFolder(const std::string& locationId) {
  (void)locationId;  // one folder holds every exit's .conf
  const std::wstring dir = VpnDir();
  if (dir.empty()) return;
  // Both levels, ignoring "already exists".
  const std::wstring root = dir.substr(0, dir.find_last_of(L'\\'));
  CreateDirectoryW(root.c_str(), nullptr);
  CreateDirectoryW(dir.c_str(), nullptr);
  ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool Configured() { return ProblemKey()[0] == '\0'; }

const char* ProblemKey() {
  std::string why;
  std::string loc;
  {
    std::lock_guard<std::mutex> lk(g_m);
    loc = g_loc;
  }
  if (!ConfUsableNow(loc, why)) return "vpn_e_noconf";
  if (WireGuardExe().empty()) return "vpn_e_nowg";
  return "";
}

bool Start(const std::string& locationId) {
  if (g_busy) return false;
  if (g_worker.joinable()) g_worker.join();
  {
    std::lock_guard<std::mutex> lk(g_m);
    g_loc = locationId;
  }
  if (ProblemKey()[0] != '\0') return false;
  g_cancel = false;
  g_busy = true;  // claimed before the thread runs, so a second press is a no-op
  SetState(State::Connecting, "");
  g_worker = std::thread(ConnectWorker);
  return true;
}

void Stop() {
  State s;
  {
    std::lock_guard<std::mutex> lk(g_m);
    s = g_state;
  }
  if (s == State::NoProvider || s == State::Ready) return;
  if (g_busy) {  // a connect or disconnect is already running: let it finish
    g_cancel = true;
    return;
  }
  if (g_worker.joinable()) g_worker.join();
  g_cancel = false;
  g_busy = true;
  SetState(State::Connecting, "");
  g_worker = std::thread(DisconnectWorker);
}

State GetState() {
  if (!Configured()) return State::NoProvider;
  std::lock_guard<std::mutex> lk(g_m);
  // A configured install with no live transition reads as Ready: "NoProvider"
  // is only ever the honest answer when the .conf or WireGuard is missing.
  return g_state == State::NoProvider ? State::Ready : g_state;
}

const char* ErrorKey() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_errKey.c_str();
}

std::string LocationId() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_loc;
}

void SelectLocation(const std::string& id) {
  std::lock_guard<std::mutex> lk(g_m);
  g_loc = id;
}

}  // namespace vpn
