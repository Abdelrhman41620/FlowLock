#include "core/tunnel.h"

#include <windows.h>
#include <ras.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <memory>
#include <string>
#include <mutex>
#include <thread>
#include <vector>

#include "core/ovpn.h"
#include "util.h"

#pragma comment(lib, "rasapi32.lib")

namespace tunnel {
namespace {

const wchar_t* kEntry = L"FlowLock VPN";

// Runs a program and waits, returning its exit code (-1 when it never started).
int Run(const std::wstring& cmd, DWORD timeoutMs) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                      nullptr, &si, &pi))
    return -1;
  const DWORD waited = WaitForSingleObject(pi.hProcess, timeoutMs);
  DWORD code = (DWORD)-1;
  GetExitCodeProcess(pi.hProcess, &code);
  if (waited != WAIT_OBJECT_0) {
    TerminateProcess(pi.hProcess, 1);
    code = (DWORD)-1;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return (int)code;
}

std::string g_detail;  // guarded by g_detailM: the tab reads it while a connect runs
std::mutex g_detailM;
std::string g_setupDetail;
std::atomic<int> g_phase{0};      // 0 idle, 1 setting the entry up, 2 dialling
std::atomic<int> g_transport{0};  // 0 l2tp, 1 sstp
HRASCONN g_conn = nullptr;
std::string g_attempts;

void SetDetail(const std::string& s) {
  std::lock_guard<std::mutex> lk(g_detailM);
  g_detail = s;
}
void AppendDetail(const std::string& s) {
  std::lock_guard<std::mutex> lk(g_detailM);
  g_detail += s;
}
void AppendAttempt() {
  std::lock_guard<std::mutex> lk(g_detailM);
  g_attempts += g_detail + " ;; ";
}
std::string GetDetail() {
  std::lock_guard<std::mutex> lk(g_detailM);
  return g_detail;
}
std::string GetAttempts() {
  std::lock_guard<std::mutex> lk(g_detailM);
  return g_attempts;
}

std::string ReadFileText(const std::wstring& path) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return std::string();
  std::string out;
  char buf[2048];
  DWORD got = 0;
  while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) out.append(buf, got);
  CloseHandle(h);
  if (out.size() > 1200) out = out.substr(out.size() - 1200);
  for (auto& c : out)
    if (c == '\r' || c == '\n') c = ' ';
  return out;
}

// One PowerShell call sets up the L2TP entry with the published credentials.
// It is the documented way to set the pre-shared key: no registry edit, no
// driver, no service. Split tunnelling is left at its default (off), so the
// relay's own routes carry the traffic.
// The entry is created by PowerShell, and the wait is capped: on a machine where
// the cmdlet is slow this used to hold the whole connect up for a minute per
// relay before a single packet was dialled.
bool Configure(const std::string& server, bool sstp, DWORD setupMs) {
  wchar_t tmp[MAX_PATH] = {0};
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring log = std::wstring(tmp) + L"flowlock-vpn-setup.txt";
  DeleteFileW(log.c_str());
  std::wstring ps = L"powershell.exe -NoProfile -NonInteractive -Command \"";
  ps += L"$ErrorActionPreference='Continue';";
  ps += L"Remove-VpnConnection -Name '" + std::wstring(kEntry) + L"' -Force -ErrorAction SilentlyContinue;";
  ps += L"Add-VpnConnection -Name '" + std::wstring(kEntry) + L"' -ServerAddress '" + Widen(server) + L"' ";
  if (sstp) {
    // What the reachability probe dialled: SSTP over TCP 443, same vpn/vpn login.
    ps += L"-TunnelType Sstp -AuthenticationMethod Pap ";
  } else {
    ps += L"-TunnelType L2tp -L2tpPsk 'vpn' -AuthenticationMethod Pap -EncryptionLevel Optional ";
  }
  ps += L"-Force *>&1 | Out-File -Encoding utf8 '" + log + L"';";
  ps += L"exit $LASTEXITCODE;";
  ps += L"\"";
  const int code = Run(ps, setupMs);
  g_setupDetail = std::string(sstp ? "setup(sstp) exit=" : "setup exit=") + std::to_string(code) + " " +
                  ReadFileText(log);
  return code == 0;
}

struct DialResult {
  DWORD code = (DWORD)-1;
  HRASCONN conn = nullptr;
};

// RasDialW has no timeout of its own and no way to cancel a dial in flight: on a
// relay that does not answer it sits there until Windows gives up, which is a
// minute or more. It runs on its own thread so the connect can stop waiting on
// its own clock; a dial that outlives the wait is hung up by Down() and its
// entry removed by the caller, so nothing is left half-connected.
bool DialBounded(const wchar_t* entry, DWORD waitMs, DialResult& out) {
  auto res = std::make_shared<DialResult>();
  auto prom = std::make_shared<std::promise<void>>();
  std::future<void> fut = prom->get_future();
  std::thread([entry, res, prom] {
    RASDIALPARAMS params{};
    params.dwSize = sizeof(params);
    wcscpy_s(params.szEntryName, entry);
    params.szPhoneNumber[0] = L'\0';
    wcscpy_s(params.szUserName, L"vpn");
    wcscpy_s(params.szPassword, L"vpn");
    HRASCONN conn = nullptr;
    res->code = RasDialW(nullptr, nullptr, &params, 0, nullptr, &conn);
    res->conn = conn;
    prom->set_value();
  }).detach();
  if (fut.wait_for(std::chrono::milliseconds(waitMs)) != std::future_status::ready) return false;
  out = *res;
  return true;
}

// Drops the connection entry entirely, so nothing is left behind in Windows'
// VPN list after a failure.
void Remove() {
  const std::wstring ps = L"powershell.exe -NoProfile -NonInteractive -Command \"" +
                          std::wstring(L"Remove-VpnConnection -Name '") + std::wstring(kEntry) +
                          L"' -Force -ErrorAction SilentlyContinue\"";
  Run(ps, 30000);
}

}  // namespace

const wchar_t* EntryName() { return kEntry; }

std::string LastAttempt() { return GetDetail(); }

std::string LastDetail() {
  const std::string attempts = GetAttempts();
  if (attempts.size() > 1400) return attempts.substr(attempts.size() - 1400);
  return attempts.empty() ? GetDetail() : attempts;
}

bool UpTransport(const vpngate::Relay& relay, bool sstp, std::string& errKey,
                 unsigned long long deadlineMs) {
  errKey.clear();
  const char* transport = sstp ? "sstp" : "l2tp";
  g_transport.store(sstp ? 1 : 0);
  // SSTP checks the relay's certificate against the name it dialled, and the
  // relay's certificate is issued for the published host name, not for the bare
  // address: dialled by IP, Windows stops at CERT_E_CN_NO_MATCH before a packet
  // moves. L2TP has no certificate to check, so it keeps the address the list
  // published, which is what the reachability probe dialled.
  const std::string addr = (sstp && !relay.host.empty()) ? relay.host : relay.ip;
  SetDetail("server=" + relay.ip + (addr != relay.ip ? " host=" + addr : "") +
            " proto=" + relay.proto + " transport=" + transport + " ");
  unsigned long long left = deadlineMs > GetTickCount64() ? deadlineMs - GetTickCount64() : 0;
  if (left < 5000) {
    errKey = "vpn_e_dial_timeout";
    return false;
  }
  // The setup call gets what is left minus the time a dial needs, and never more
  // than 12 seconds: the budget has to reach the SSTP attempt, which is the one
  // that can still get through on a line that blocks L2TP.
  const DWORD setupMs = (DWORD)(std::min<unsigned long long>(left - 4000, 12000));
  g_phase.store(1);
  if (!Configure(addr, sstp, setupMs)) {
    g_phase.store(0);
    // A half-created entry would sit in his VPN list forever, so a failed setup
    // removes it again before returning.
    Remove();
    errKey = "vpn_e_install";
    return false;
  }
  left = deadlineMs > GetTickCount64() ? deadlineMs - GetTickCount64() : 0;
  const DWORD waitMs =
      (DWORD)(std::min<unsigned long long>((std::max<unsigned long long>)(left, 3000), 15000));
  DialResult dr;
  g_phase.store(2);
  if (!DialBounded(kEntry, waitMs, dr)) {
    g_phase.store(0);
    AppendDetail("| dial=no answer within " + std::to_string((unsigned long)waitMs) + " ms");
    AppendAttempt();
    Down();
    Remove();
    errKey = "vpn_e_dial_timeout";
    return false;
  }
  g_phase.store(0);
  wchar_t why[512] = {0};
  if (dr.code != 0) RasGetErrorStringW(dr.code, why, 511);
  SetDetail("server=" + relay.ip + (addr != relay.ip ? " host=" + addr : "") + " proto=" + relay.proto +
            " transport=" + transport + " | " + g_setupDetail + " | dial=" +
            std::to_string((unsigned long)dr.code) + " " + Narrow(why));
  AppendAttempt();
  if (dr.code != 0) {
    if (dr.conn) RasHangUpW(dr.conn);
    // 691 is a rejected credential; everything else is the relay or the network.
    errKey = (dr.code == 691) ? "vpn_e_auth" : "vpn_e_tunnel";
    Down();
    Remove();
    return false;
  }
  // Keep the handle so Stop hangs the connection up properly. Hanging up here
  // would disconnect the tunnel that was just established.
  g_conn = dr.conn;
  return Alive();
}

bool Up(const vpngate::Relay& relay, std::string& errKey, unsigned long long deadlineMs) {
  return UpTransport(relay, false, errKey, deadlineMs);
}

bool UpSstp(const vpngate::Relay& relay, std::string& errKey, unsigned long long deadlineMs) {
  return UpTransport(relay, true, errKey, deadlineMs);
}

Phase CurrentPhase() {
  switch (g_phase.load()) {
    case 1: return Phase::SettingUp;
    case 2: return Phase::Dialing;
    default: return Phase::Idle;
  }
}

const char* TransportName() {
  if (ovpn::Alive()) return "openvpn";
  return g_transport.load() == 1 ? "sstp" : "l2tp";
}

void Down() {
  // The bundled client, when this attempt used it. It removes its own routes on
  // the way out; nothing is left for the repair path to guess at.
  ovpn::Down();
  if (g_conn) {
    RasHangUpW(g_conn);
    g_conn = nullptr;
  }
  // Also ask Windows directly, in case the handle is gone (app restarted).
  Run(L"rasdial.exe \"" + std::wstring(kEntry) + L"\" /disconnect", 20000);
  // Give the adapter time to go away before anyone checks the connection again.
  for (int i = 0; i < 20; i++) {
    if (!Alive()) break;
    Sleep(500);
  }
}

bool Alive() {
  if (ovpn::Alive()) return true;
  // The handle we dialled with is the direct answer; the enumeration is only a
  // fallback for a connection this process did not make.
  if (g_conn) {
    RASCONNSTATUS status{};
    status.dwSize = sizeof(status);
    if (RasGetConnectStatusW(g_conn, &status) == 0) return status.rasconnstate == RASCS_Connected;
    g_conn = nullptr;
  }
  RASCONN conns[8];
  ZeroMemory(conns, sizeof(conns));
  conns[0].dwSize = sizeof(RASCONN);
  DWORD size = sizeof(conns), count = 0;
  if (RasEnumConnectionsW(conns, &size, &count) != 0) return false;
  for (DWORD i = 0; i < count && i < 8; i++)
    if (wcscmp(conns[i].szEntryName, kEntry) == 0) return true;
  return false;
}

}  // namespace tunnel
