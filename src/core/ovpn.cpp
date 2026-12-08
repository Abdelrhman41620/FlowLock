#include "core/ovpn.h"

#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "core/vpngate.h"
#include "util.h"

#pragma comment(lib, "ws2_32.lib")

namespace ovpn {
namespace {

std::mutex g_m;
PROCESS_INFORMATION g_pi{};
bool g_running = false;
std::string g_tail;

// Local management socket: the only way to stop the client so it removes its
// own routes. Killing the process instead would leave the machine with a route
// that points at a dead adapter, which is the same as no internet.
constexpr int kMgmtPort = 25341;
const char* kMgmtPw = "flowlock-local-only";

std::filesystem::path ExeDir() {
  wchar_t buf[MAX_PATH] = {0};
  const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (n == 0) return std::filesystem::path(L".");
  return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

std::filesystem::path DataDir() {
  wchar_t buf[MAX_PATH] = {0};
  DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH);
  std::filesystem::path p = n ? std::filesystem::path(std::wstring(buf, n)) : ExeDir();
  p /= L"FlowLock";
  p /= L"openvpn";
  std::error_code ec;
  std::filesystem::create_directories(p, ec);
  return p;
}

std::string ReadTail(const std::filesystem::path& p, size_t keep) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return std::string();
  std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (all.size() > keep) all = all.substr(all.size() - keep);
  for (auto& c : all)
    if (c == '\r') c = ' ';
  return all;
}

void SetTail(const std::string& s) {
  std::lock_guard<std::mutex> lk(g_m);
  g_tail = s;
}

std::string Tail() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_tail;
}

// Runs a program, waits for it, and says nothing about it.
int RunQuiet(const std::wstring& cmd, DWORD timeoutMs) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                      &si, &pi))
    return -1;
  WaitForSingleObject(pi.hProcess, timeoutMs);
  DWORD code = (DWORD)-1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return (int)code;
}

// The relay's published config, rewritten for this mode: TCP 443, our own
// credentials file, and a local management socket so the client can be asked to
// shut down. Everything else - certificates, tls-auth, ciphers - is the
// relay's own and is left exactly as published.
bool WriteConfig(const vpngate::Relay& relay, const std::filesystem::path& cfg,
                 const std::filesystem::path& auth, std::string& why) {
  std::string raw;
  if (!vpngate::DecodeConfig(relay.config, raw) || raw.size() < 64) {
    why = "config-decode";
    return false;
  }
  // This text came off the network, and the client that reads it runs with this
  // app's Administrator token. It is checked line by line before it is written.
  std::string body;
  if (!FilterConfig(raw, body, why)) return false;
  std::string out;
  out += "client\n";
  out += "dev tun\n";
  out += "proto tcp\n";
  out += "remote " + relay.ip + " 443\n";
  out += "nobind\n";
  out += "verb 4\n";
  size_t pos = 0;
  while (pos < body.size()) {
    size_t eol = body.find('\n', pos);
    if (eol == std::string::npos) eol = body.size();
    std::string line = body.substr(pos, eol - pos);
    pos = eol + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    const std::string low = Lower(line);
    // These are the lines this mode decides for itself. Everything else is kept.
    if (low.rfind("client", 0) == 0 || low.rfind("dev ", 0) == 0 || low.rfind("proto ", 0) == 0 ||
        low.rfind("remote ", 0) == 0 || low.rfind("auth-user-pass", 0) == 0 ||
        low.rfind("nobind", 0) == 0 || low.rfind("verb", 0) == 0 || low.rfind("resolv-retry", 0) == 0)
      continue;
    out += line + "\n";
  }
  std::ofstream f(cfg, std::ios::binary | std::ios::trunc);
  if (!f) {
    why = "config-write";
    return false;
  }
  f.write(out.data(), (std::streamsize)out.size());
  return true;
}

// Says one thing to the local management socket and closes it again.
bool Mgmt(const std::string& command, std::string& reply) {
  SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == INVALID_SOCKET) return false;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons((u_short)kMgmtPort);
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  bool ok = connect(s, (sockaddr*)&addr, sizeof(addr)) == 0;
  if (ok) {
    DWORD tv = 2000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
    char buf[1024];
    int n = recv(s, buf, sizeof(buf) - 1, 0);  // the greeting
    if (n > 0) reply.assign(buf, n);
    const std::string pw = std::string("PASSWORD:") + kMgmtPw + "\n";
    send(s, pw.data(), (int)pw.size(), 0);
    n = recv(s, buf, sizeof(buf) - 1, 0);
    if (n > 0) reply.append(buf, n);
    if (!command.empty()) {
      const std::string cmd = command + "\n";
      send(s, cmd.data(), (int)cmd.size(), 0);
      n = recv(s, buf, sizeof(buf) - 1, 0);
      if (n > 0) reply.append(buf, n);
    }
  }
  closesocket(s);
  return ok;
}

}  // namespace

namespace {

bool AllowedKey(const std::string& k) {
  // Everything a VPNGate client config needs and nothing that can act on the
  // machine. Deliberately generous on the crypto and routing side, because a
  // relay we have never seen must still connect.
  static const char* kAllowed[] = {
      "client", "dev", "dev-type", "proto", "remote", "remote-random", "remote-random-hostname",
      "nobind", "auth-user-pass", "auth-nocache", "auth", "cipher", "data-ciphers",
      "data-ciphers-fallback", "ca", "cert", "key", "tls-auth", "tls-crypt", "tls-crypt-v2",
      "tls-client", "tls-version-min", "remote-cert-tls", "remote-cert-ku", "remote-cert-eku",
      "verify-x509-name", "key-direction", "persist-key", "persist-tun", "resolv-retry", "verb",
      "mute", "mute-replay-warnings", "reneg-sec", "ping", "ping-restart", "ping-timer-rem",
      "keepalive", "connect-timeout", "connect-retry", "connect-retry-max", "pull", "pull-filter",
      "redirect-gateway", "route", "route-metric", "route-nopull", "route-delay", "dhcp-option",
      "tun-mtu", "tun-mtu-extra", "fragment", "mssfix", "sndbuf", "rcvbuf", "comp-lzo",
      "comp-noadapt", "allow-compression", "float", "topology", "single-session", "inactive",
      "block-outside-dns", "register-dns", "explicit-exit-notify"};
  for (const char* a : kAllowed)
    if (k == a) return true;
  return false;
}

bool RefusedKey(const std::string& k) {
  // The directives that turn a config file into a way to run a program, or that
  // hand the client a hook it could be made to use later.
  static const char* kRefused[] = {
      "plugin", "up", "down", "up-restart", "down-pre", "ipchange", "script-security",
      "client-connect", "client-disconnect", "learn-address", "tls-verify",
      "auth-user-pass-verify", "route-up", "daemon", "writepid", "chroot", "user", "group"};
  for (const char* a : kRefused)
    if (k == a) return true;
  return false;
}

bool BlockAllowed(const std::string& tag) {
  static const char* kOk[] = {"ca", "cert", "key", "tls-auth", "tls-crypt", "tls-crypt-v2",
                              "extra-certs"};
  for (const char* a : kOk)
    if (tag == a) return true;
  return false;
}

}  // namespace

bool FilterConfig(const std::string& raw, std::string& out, std::string& why) {
  out.clear();
  why.clear();
  bool inBlock = false;
  std::string blockTag;
  size_t pos = 0;
  while (pos < raw.size()) {
    size_t eol = raw.find('\n', pos);
    if (eol == std::string::npos) eol = raw.size();
    std::string line = raw.substr(pos, eol - pos);
    pos = eol + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    if (inBlock) {
      // Inside a certificate block the text is data, not directives.
      out += line + "\n";
      if (line.find("</" + blockTag + ">") != std::string::npos) {
        inBlock = false;
        blockTag.clear();
      }
      continue;
    }
    if (line.empty() || line[0] == '#' || line[0] == ';') {
      out += line + "\n";
      continue;
    }
    if (line[0] == '<') {
      const size_t close = line.find('>');
      const std::string tag = close == std::string::npos ? std::string("?") : line.substr(1, close - 1);
      if (!BlockAllowed(tag)) {
        why = "block:" + tag;
        return false;
      }
      out += line + "\n";
      if (line.find("</" + tag + ">") == std::string::npos) {
        inBlock = true;
        blockTag = tag;
      }
      continue;
    }
    const size_t sp = line.find_first_of(" \t");
    const std::string key = Lower(sp == std::string::npos ? line : line.substr(0, sp));
    if (RefusedKey(key)) {
      why = "refused:" + key;
      return false;
    }
    if (!AllowedKey(key)) {
      why = "unknown:" + key;
      return false;
    }
    out += line + "\n";
  }
  if (inBlock) {
    why = "block-unclosed:" + blockTag;
    return false;
  }
  return true;
}

std::string ExePath() { return Narrow((ExeDir() / L"openvpn" / L"openvpn.exe").wstring()); }

bool Available() { return GetFileAttributesW((ExeDir() / L"openvpn" / L"openvpn.exe").c_str()) != INVALID_FILE_ATTRIBUTES; }

bool Up(const vpngate::Relay& relay, std::string& errKey, unsigned long long deadlineMs) {
  errKey.clear();
  SetTail("entered " + relay.ip);
  if (!Available()) {
    SetTail("client missing: " + ExePath());
    errKey = "vpn_e_noclient";
    return false;
  }
  const std::filesystem::path dir = DataDir();
  const std::filesystem::path cfg = dir / L"relay.ovpn";
  const std::filesystem::path auth = dir / L"auth.txt";
  const std::filesystem::path log = dir / L"client.log";
  const std::filesystem::path pw = dir / L"mgmt.txt";
  std::error_code ec;
  std::filesystem::remove(log, ec);
  std::string why;
  if (!WriteConfig(relay, cfg, auth, why)) {
    SetTail("config: " + why);
    errKey = (why.rfind("refused:", 0) == 0 || why.rfind("unknown:", 0) == 0 ||
              why.rfind("block", 0) == 0)
                 ? "vpn_e_badconfig"
                 : "vpn_e_tunnel";
    return false;
  }
  {
    std::ofstream a(auth, std::ios::binary | std::ios::trunc);
    a << "vpn\nvpn\n";  // the published VPNGate credentials
  }
  {
    std::ofstream p(pw, std::ios::binary | std::ios::trunc);
    p << kMgmtPw << "\n";
  }
  const std::filesystem::path errf = dir / L"client-err.txt";
  std::error_code ec2;
  std::filesystem::remove(errf, ec2);
  const std::wstring exe = (ExeDir() / L"openvpn" / L"openvpn.exe").wstring();
  std::wstring cmd = L"\"" + exe + L"\" --config \"" + cfg.wstring() + L"\" --auth-user-pass \"" +
                     auth.wstring() + L"\" --log \"" + log.wstring() + L"\" --management 127.0.0.1 " +
                     std::to_wstring(kMgmtPort) + L" \"" + pw.wstring() +
                     L"\" --connect-timeout 12 --connect-retry-max 1 --ping 10 --ping-restart 60";
  // The client's own output, captured rather than dropped: when it refuses its
  // options it says so on stderr and never opens the log file, and then the
  // exit code is all a hidden process leaves behind.
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE hErr = CreateFileW(errf.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW | (hErr == INVALID_HANDLE_VALUE ? 0 : STARTF_USESTDHANDLES);
  si.wShowWindow = SW_HIDE;
  if (hErr != INVALID_HANDLE_VALUE) {
    si.hStdOutput = hErr;
    si.hStdError = hErr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  }
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  const BOOL started = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, hErr != INVALID_HANDLE_VALUE,
                                      CREATE_NO_WINDOW, nullptr, (ExeDir() / L"openvpn").c_str(), &si, &pi);
  if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);
  if (!started) {
    SetTail("client start failed, error " + std::to_string(GetLastError()));
    errKey = "vpn_e_tunnel";
    return false;
  }
  {
    std::lock_guard<std::mutex> lk(g_m);
    if (g_running && g_pi.hProcess) {
      TerminateProcess(g_pi.hProcess, 0);
      CloseHandle(g_pi.hThread);
      CloseHandle(g_pi.hProcess);
    }
    g_pi = pi;
    g_running = true;
  }
  // The handshake is the wait: TCP connect, TLS, auth, then the route change.
  const unsigned long long until = deadlineMs > 4000 ? deadlineMs - 4000 : GetTickCount64() + 15000;
  bool up = false;
  std::string last;
  while (GetTickCount64() < until) {
    if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) break;  // client gave up
    last = ReadTail(log, 4000);
    if (last.find("Initialization Sequence Completed") != std::string::npos) {
      up = true;
      break;
    }
    if (last.find("AUTH_FAILED") != std::string::npos ||
        last.find("Cannot open TUN") != std::string::npos ||
        last.find("All TAP-Windows adapters") != std::string::npos ||
        last.find("Exiting due to fatal error") != std::string::npos ||
        last.find("Options error") != std::string::npos)
      break;
    Sleep(500);
  }
  if (!up) {
    last = ReadTail(log, 4000);
    // The client is started hidden with its output in a log file; when it dies
    // before writing one, the exit code is the only thing that says why.
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    std::string err = ReadTail(errf, 1200);
    last = "client-exit=" + std::to_string(code) + " log=" + (last.empty() ? "(empty)" : last) +
           " stderr=" + (err.empty() ? "(empty)" : err);
  }
  SetTail(last);
  if (!up) {
    Down();
    errKey = (last.find("AUTH_FAILED") != std::string::npos) ? "vpn_e_auth" : "vpn_e_tunnel";
    return false;
  }
  return true;
}

bool Alive() {
  std::lock_guard<std::mutex> lk(g_m);
  if (!g_running || !g_pi.hProcess) return false;
  return WaitForSingleObject(g_pi.hProcess, 0) == WAIT_TIMEOUT;
}

void Down() {
  PROCESS_INFORMATION pi{};
  bool running = false;
  {
    std::lock_guard<std::mutex> lk(g_m);
    pi = g_pi;
    running = g_running;
  }
  if (!running || !pi.hProcess) return;
  // Ask first: the client then removes its routes and restores DNS on the way
  // out. Only a client that will not go is killed, and then its two half-routes
  // are removed by hand so nothing is left pointing at a dead adapter.
  std::string reply;
  Mgmt("signal SIGTERM", reply);
  bool gone = WaitForSingleObject(pi.hProcess, 6000) == WAIT_OBJECT_0;
  if (!gone) {
    TerminateProcess(pi.hProcess, 0);
    WaitForSingleObject(pi.hProcess, 3000);
    RunQuiet(L"route.exe delete 0.0.0.0 mask 128.0.0.0", 8000);
    RunQuiet(L"route.exe delete 128.0.0.0 mask 128.0.0.0", 8000);
  }
  std::lock_guard<std::mutex> lk(g_m);
  CloseHandle(g_pi.hThread);
  CloseHandle(g_pi.hProcess);
  g_pi = PROCESS_INFORMATION{};
  g_running = false;
}

std::string LastLog() { return Tail(); }

}  // namespace ovpn
