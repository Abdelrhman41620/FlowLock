#include "core/tunnel.h"

#include <windows.h>
#include <ras.h>

#include <cstdio>
#include <string>
#include <vector>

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

std::string g_detail;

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
bool Configure(const std::string& server) {
  wchar_t tmp[MAX_PATH] = {0};
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring log = std::wstring(tmp) + L"flowlock-vpn-setup.txt";
  DeleteFileW(log.c_str());
  std::wstring ps = L"powershell.exe -NoProfile -NonInteractive -Command \"";
  ps += L"$ErrorActionPreference='Continue';";
  ps += L"Remove-VpnConnection -Name '" + std::wstring(kEntry) + L"' -Force -ErrorAction SilentlyContinue;";
  ps += L"Add-VpnConnection -Name '" + std::wstring(kEntry) + L"' -ServerAddress '" + Widen(server) +
        L"' -TunnelType L2tp -L2tpPsk 'vpn' -AuthenticationMethod Pap -EncryptionLevel Optional "
        L"-Force *>&1 | Out-File -Encoding utf8 '" + log + L"';";
  ps += L"exit $LASTEXITCODE;";
  ps += L"\"";
  const int code = Run(ps, 60000);
  g_detail = ReadFileText(log);
  return code == 0;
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

std::string LastDetail() { return g_detail; }

bool Up(const vpngate::Relay& relay, std::string& errKey) {
  errKey.clear();
  g_detail = "server=" + relay.ip + " proto=" + relay.proto + " ";
  if (!Configure(relay.ip)) {
    // A half-created entry would sit in his VPN list forever, so a failed setup
    // removes it again before returning.
    Remove();
    errKey = "vpn_e_install";
    return false;
  }
  // The dial's own words are the only honest explanation of a failure, so they
  // are captured and kept with the setup output.
  wchar_t tmp2[MAX_PATH] = {0};
  GetTempPathW(MAX_PATH, tmp2);
  const std::wstring dialLog = std::wstring(tmp2) + L"flowlock-vpn-dial.txt";
  DeleteFileW(dialLog.c_str());
  const std::wstring cmd = L"cmd.exe /c rasdial.exe \"" + std::wstring(kEntry) +
                           L"\" vpn vpn > \"" + dialLog + L"\" 2>&1";
  const int code = Run(cmd, 60000);
  g_detail += " | dial exit=" + std::to_string(code) + " " + ReadFileText(dialLog);
  if (code != 0) {
    // 691 is a rejected credential, 868 an unreachable server, 720 no PPP.
    errKey = (code == 691) ? "vpn_e_auth" : "vpn_e_tunnel";
    Down();
    Remove();
    return false;
  }
  return Alive();
}

void Down() {
  Run(L"rasdial.exe \"" + std::wstring(kEntry) + L"\" /disconnect", 20000);
}

bool Alive() {
  DWORD count = 0, size = 0;
  RasEnumConnections(nullptr, &size, &count);
  if (size == 0) return false;
  std::vector<BYTE> buf(size);
  count = 0;
  if (RasEnumConnectionsW((LPRASCONN)buf.data(), &size, &count) != 0) return false;
  auto* conns = (LPRASCONN)buf.data();
  for (DWORD i = 0; i < count; i++)
    if (wcscmp(conns[i].szEntryName, kEntry) == 0) return true;
  return false;
}

}  // namespace tunnel
