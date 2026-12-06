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

// One PowerShell call sets up the L2TP entry with the published credentials.
// It is the documented way to set the pre-shared key; nothing in the registry
// is edited and no driver or service is installed.
bool Configure(const std::string& server) {
  std::wstring ps = L"powershell.exe -NoProfile -NonInteractive -Command \"";
  ps += L"$ErrorActionPreference='Stop';";
  ps += L"Remove-VpnConnection -Name '" + std::wstring(kEntry) + L"' -Force -ErrorAction SilentlyContinue;";
  ps += L"Add-VpnConnection -Name '" + std::wstring(kEntry) + L"' -ServerAddress '" + Widen(server) +
        L"' -TunnelType L2tp -L2tpPsk 'vpn' -AuthenticationMethod Pap -EncryptionLevel Optional "
        L"-SplitTunneling:$false -RememberCredential:$true -Force;";
  ps += L"Add-VpnConnectionRoute -ConnectionName '" + std::wstring(kEntry) +
        L"' -DestinationPrefix '0.0.0.0/0' -ErrorAction SilentlyContinue;";
  ps += L"\"";
  return Run(ps, 60000) == 0;
}

}  // namespace

const wchar_t* EntryName() { return kEntry; }

bool Up(const vpngate::Relay& relay, std::string& errKey) {
  errKey.clear();
  if (!Configure(relay.ip)) {
    errKey = "vpn_e_install";
    return false;
  }
  const std::wstring cmd = L"rasdial.exe \"" + std::wstring(kEntry) + L"\" vpn vpn";
  const int code = Run(cmd, 45000);
  if (code != 0) {
    // 691 is a rejected credential, 868 an unreachable server, 720 no PPP.
    errKey = (code == 691) ? "vpn_e_auth" : "vpn_e_tunnel";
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
