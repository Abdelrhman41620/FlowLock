#include "core/light.h"
#include "util.h"
#include <windows.h>
#include <netfw.h>
#include <objbase.h>
#include <cstdio>
#include <vector>

namespace {

// Every rule we create carries this name prefix and this group, so it can be
// listed, explained and removed again without guessing.
constexpr wchar_t kPrefix[] = L"FlowLock";
constexpr wchar_t kGroup[] = L"FlowLock";
constexpr wchar_t kQosPrefix[] = L"FlowLock-up-";

std::string Hash8(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) {
    h ^= c;
    h *= 16777619u;
  }
  char b[16];
  std::snprintf(b, sizeof b, "%08x", h);
  return b;
}

std::string ExeNameOf(const std::string& path) {
  size_t p = path.find_last_of("\\/");
  return p == std::string::npos ? path : path.substr(p + 1);
}

std::wstring BlockName(const std::string& path) {
  return Widen(std::string("FlowLock block ") + ExeNameOf(path) + " " + Hash8(Lower(path)));
}

// Every rule name this app created, read back from Windows itself.
std::vector<std::wstring> CollectNames(INetFwRules* rules) {
  std::vector<std::wstring> out;
  IUnknown* en = nullptr;
  if (FAILED(rules->get__NewEnum(&en)) || !en) return out;
  IEnumVARIANT* ev = nullptr;
  if (SUCCEEDED(en->QueryInterface(IID_IEnumVARIANT, (void**)&ev)) && ev) {
    VARIANT v;
    VariantInit(&v);
    while (ev->Next(1, &v, nullptr) == S_OK) {
      if (v.vt == VT_DISPATCH) {
        INetFwRule* r = nullptr;
        if (SUCCEEDED(v.pdispVal->QueryInterface(__uuidof(INetFwRule), (void**)&r)) && r) {
          BSTR nm = nullptr;
          if (SUCCEEDED(r->get_Name(&nm)) && nm) {
            if (wcsncmp(nm, kPrefix, wcslen(kPrefix)) == 0) out.emplace_back(nm);
            SysFreeString(nm);
          }
          r->Release();
        }
      }
      VariantClear(&v);
    }
    ev->Release();
  }
  en->Release();
  return out;
}
std::wstring QosName(const std::string& path) { return std::wstring(kQosPrefix) + Widen(Hash8(Lower(path))); }

struct Bstr {
  BSTR b = nullptr;
  explicit Bstr(const wchar_t* s) { b = SysAllocString(s ? s : L""); }
  ~Bstr() {
    if (b) SysFreeString(b);
  }
  operator BSTR() const { return b; }
};

std::wstring PsQuote(const std::wstring& s) {
  std::wstring out = L"'";
  for (wchar_t c : s) {
    if (c == L'\'') out += L"''";
    else out += c;
  }
  out += L"'";
  return out;
}

// Runs a PowerShell command with no window, waits for it, returns its exit code.
// -1 means it could not be started or it timed out.
int RunPs(const std::wstring& script) {
  std::wstring cmd = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"";
  for (wchar_t c : script) {
    if (c == L'"') cmd += L"\\\"";
    else cmd += c;
  }
  cmd += L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  std::wstring mut = cmd;
  if (!CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    return -1;
  DWORD rc = WaitForSingleObject(pi.hProcess, 20000);
  int code = -1;
  if (rc == WAIT_OBJECT_0) {
    DWORD e = 1;
    if (GetExitCodeProcess(pi.hProcess, &e)) code = (int)e;
  } else {
    TerminateProcess(pi.hProcess, 1);
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return code;
}

}  // namespace

bool LightRules::open(std::string& err) {
  HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (hr == S_OK || hr == S_FALSE) com_ = true;
  if (hr == RPC_E_CHANGED_MODE) com_ = false;  // already on another apartment, still usable
  INetFwPolicy2* pol = nullptr;
  hr = CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, __uuidof(INetFwPolicy2),
                        (void**)&pol);
  if (FAILED(hr) || !pol) {
    err = "Windows Firewall is not reachable (CoCreateInstance NetFwPolicy2 failed)";
    return false;
  }
  INetFwRules* rules = nullptr;
  hr = pol->get_Rules(&rules);
  if (FAILED(hr) || !rules) {
    pol->Release();
    err = "Windows Firewall rules are not readable";
    return false;
  }
  policy_ = pol;
  rules_ = rules;
  return true;
}

void LightRules::close() {
  if (rules_) {
    ((INetFwRules*)rules_)->Release();
    rules_ = nullptr;
  }
  if (policy_) {
    ((INetFwPolicy2*)policy_)->Release();
    policy_ = nullptr;
  }
  blocked_.clear();
  throttled_.clear();
}

bool LightRules::addBlock(const std::string& path, std::string& err) {
  if (!rules_) {
    err = "firewall not open";
    return false;
  }
  // The firewall API rejects over-long paths and a few characters outright.
  if (path.size() > 250 || path.find('|') != std::string::npos) {
    err = "Windows Firewall cannot take a rule for " + ExeNameOf(path) + " (path not accepted)";
    return false;
  }
  INetFwRule* r = nullptr;
  HRESULT hr = CoCreateInstance(__uuidof(NetFwRule), nullptr, CLSCTX_INPROC_SERVER, __uuidof(INetFwRule),
                                (void**)&r);
  if (FAILED(hr) || !r) {
    err = "could not create a firewall rule";
    return false;
  }
  Bstr name(BlockName(path).c_str());
  Bstr desc(L"Created by FlowLock. Blocks this program's traffic, both directions. Removed when FlowLock exits or is uninstalled.");
  Bstr group(kGroup);
  Bstr app(Widen(path).c_str());
  r->put_Name(name);
  r->put_Description(desc);
  r->put_Grouping(group);
  r->put_ApplicationName(app);
  r->put_Protocol(NET_FW_IP_PROTOCOL_ANY);
  r->put_Direction(NET_FW_RULE_DIR_OUT);
  r->put_Action(NET_FW_ACTION_BLOCK);
  r->put_Profiles(NET_FW_PROFILE2_ALL);
  r->put_Enabled(VARIANT_TRUE);
  hr = ((INetFwRules*)rules_)->Add(r);
  r->Release();
  if (FAILED(hr)) {
    char hb[16];
    std::snprintf(hb, sizeof hb, "0x%08lx", (unsigned long)hr);
    err = (hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) || hr == E_ACCESSDENIED)
              ? "Windows Firewall refused the rule for " + ExeNameOf(path) +
                    ": run FlowLock as Administrator"
              : "Windows Firewall refused the rule for " + ExeNameOf(path) + " (hr=" + hb + ")";
    return false;
  }
  // The driver path drops packets in both directions, so the same toggle has to
  // mean the same thing here: an outbound-only rule let a blocked app keep
  // receiving, and a blocked downloader keep downloading.
  {
    INetFwRule* in = nullptr;
    hr = CoCreateInstance(__uuidof(NetFwRule), nullptr, CLSCTX_INPROC_SERVER, __uuidof(INetFwRule),
                          (void**)&in);
    if (SUCCEEDED(hr) && in) {
      BSTR name = nullptr, prog = nullptr;
      // The inbound rule carries the same prefix as the outbound one, so
      // unblock removes both by the name it already looks for.
      std::wstring nm = Widen(std::string("FlowLock block ") + ExeNameOf(path) + " " + Hash8(Lower(path)) + " (in)");
      std::wstring wpath = Widen(path);
      name = SysAllocString(nm.c_str());
      prog = SysAllocString(wpath.c_str());
      in->put_Name(name);
      in->put_ApplicationName(prog);
      in->put_Direction(NET_FW_RULE_DIR_IN);
      in->put_Action(NET_FW_ACTION_BLOCK);
      in->put_Profiles(NET_FW_PROFILE2_ALL);
      in->put_Enabled(VARIANT_TRUE);
      ((INetFwRules*)rules_)->Add(in);
      SysFreeString(name);
      SysFreeString(prog);
      in->Release();
    }
  }
  blocked_.insert(path);
  return true;
}

bool LightRules::removeBlock(const std::string& path, std::string& err) {
  if (!rules_) return false;
  INetFwRules* rules = (INetFwRules*)rules_;
  // Both directions. The inbound rule carries a " (in)" suffix, so removing the
  // outbound one alone left the app unable to receive while the window said it
  // was unblocked - and every block/unblock cycle stacked another orphan.
  const std::wstring out = BlockName(path);
  const std::wstring in = out + L" (in)";
  bool removedAny = false;
  for (const auto& nm : CollectNames(rules)) {
    if (nm == out || nm == in) {
      Bstr b(nm.c_str());
      HRESULT hr = rules->Remove(b);
      if (FAILED(hr)) {
        err = "could not remove a firewall rule";
        return false;
      }
      removedAny = true;
    }
  }
  blocked_.erase(path);
  return removedAny || true;
}

int LightRules::setBlocked(const std::set<std::string>& paths, std::string& err) {
  for (const auto& p : paths)
    if (!blocked_.count(p)) addBlock(p, err);
  std::vector<std::string> gone;
  for (const auto& p : blocked_)
    if (!paths.count(p)) gone.push_back(p);
  for (const auto& p : gone) removeBlock(p, err);
  return (int)blocked_.size();
}

bool LightRules::applyQos(const std::string& path, long long bits, std::string& err) {
  std::wstring script = L"New-NetQosPolicy -Name " + PsQuote(QosName(path)) + L" -AppPathNameMatchCondition " +
                        PsQuote(Widen(path)) + L" -ThrottleRateActionBitsPerSecond " + std::to_wstring(bits) +
                        L" -PolicyStore ActiveStore -Confirm:$false -ErrorAction Stop | Out-Null";
  int rc = RunPs(script);
  if (rc != 0) {
    err = "Windows QoS refused the upload limit (code " + std::to_string(rc) + ")";
    return false;
  }
  throttled_[path] = bits;
  return true;
}

bool LightRules::dropQos(const std::string& path, std::string& err) {
  std::wstring script = L"Remove-NetQosPolicy -Name " + PsQuote(QosName(path)) +
                        L" -PolicyStore ActiveStore -Confirm:$false -ErrorAction SilentlyContinue | Out-Null";
  int rc = RunPs(script);
  throttled_.erase(path);
  if (rc != 0) {
    err = "Windows QoS refused to drop an upload limit (code " + std::to_string(rc) + ")";
    return false;
  }
  return true;
}

int LightRules::setThrottled(const std::map<std::string, long long>& bits, std::string& err) {
  // One PowerShell launch for the whole set. Launching once per policy meant a
  // click that changed five apps spawned five shells, each of which could sit
  // there until its timeout, and the last failure hid every earlier one. Each
  // policy is removed before it is created, so re-running the same set after a
  // failure is harmless.
  std::wstring script;
  int changes = 0;
  for (const auto& kv : bits) {
    auto it = throttled_.find(kv.first);
    if (it != throttled_.end() && it->second == kv.second) continue;
    const std::wstring name = PsQuote(QosName(kv.first));
    script += L"Remove-NetQosPolicy -Name " + name +
              L" -PolicyStore ActiveStore -Confirm:$false -ErrorAction SilentlyContinue | Out-Null; ";
    script += L"New-NetQosPolicy -Name " + name + L" -AppPathNameMatchCondition " + PsQuote(Widen(kv.first)) +
              L" -ThrottleRateActionBitsPerSecond " + std::to_wstring(kv.second) +
              L" -PolicyStore ActiveStore -Confirm:$false -ErrorAction Stop | Out-Null; ";
    changes++;
  }
  for (const auto& kv : throttled_) {
    if (bits.count(kv.first)) continue;
    script += L"Remove-NetQosPolicy -Name " + PsQuote(QosName(kv.first)) +
              L" -PolicyStore ActiveStore -Confirm:$false -ErrorAction SilentlyContinue | Out-Null; ";
    changes++;
  }
  if (changes == 0) return (int)throttled_.size();
  if (RunPs(script) != 0) {
    // The map is left as it was, so the next tick retries the whole set instead
    // of believing a limit that Windows never took.
    err = "Windows QoS refused the upload limits";
    return (int)throttled_.size();
  }
  throttled_ = bits;
  return (int)throttled_.size();
}

int LightRules::countRules() {
  if (!rules_) return -1;
  return (int)CollectNames((INetFwRules*)rules_).size();
}

int LightRules::countQos() {
  std::wstring script =
      L"@(Get-NetQosPolicy -PolicyStore ActiveStore -ErrorAction SilentlyContinue | "
      L"Where-Object { $_.Name -like 'FlowLock*' }).Count";
  std::wstring cmd = L"powershell.exe -NoProfile -NonInteractive -Command \"" + script + L"\"";
  // read the count back out of the child's output
  std::wstring out;
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE rd = nullptr, wr = nullptr;
  if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
  SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = wr;
  si.hStdError = wr;
  si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  PROCESS_INFORMATION pi{};
  std::wstring mut = cmd;
  int result = -1;
  if (CreateProcessW(nullptr, mut.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    CloseHandle(wr);
    char buf[256];
    DWORD got = 0;
    while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) out.append(buf, buf + got);
    WaitForSingleObject(pi.hProcess, 20000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::string a = Narrow(out);
    size_t p = a.find_first_of("0123456789");
    if (p != std::string::npos) result = atoi(a.c_str() + p);
  } else {
    // rd is closed once, below: closing it here too was a double close on the
    // path where the process never started, which cppcheck flagged as
    // [doubleFree] and which can free a handle number Windows has already
    // handed to something else.
    CloseHandle(wr);
  }
  CloseHandle(rd);
  return result;
}

int LightRules::purgeAll() {
  int n = 0;
  if (rules_) {
    INetFwRules* rules = (INetFwRules*)rules_;
    std::vector<std::wstring> names = CollectNames(rules);
    for (const auto& nm : names) {
      Bstr b(nm.c_str());
      if (SUCCEEDED(rules->Remove(b))) n++;
    }
  }
  blocked_.clear();
  throttled_.clear();
  // QoS policies are only created through PowerShell, so they are only removed
  // through it too. No policy means the command does nothing.
  RunPs(L"Get-NetQosPolicy -PolicyStore ActiveStore -ErrorAction SilentlyContinue | "
        L"Where-Object { $_.Name -like 'FlowLock*' } | Remove-NetQosPolicy -Confirm:$false -ErrorAction SilentlyContinue");
  return n;
}
