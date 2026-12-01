#include "ui/voicefix.h"
#include <windows.h>
#include <winreg.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <cwctype>
#include <vector>
#include "util.h"

namespace {

bool RegReadStrW(HKEY root, const wchar_t* sub, REGSAM sam, const wchar_t* value,
                 std::wstring& out) {
  HKEY k;
  if (RegOpenKeyExW(root, sub, 0, KEY_READ | sam, &k) != ERROR_SUCCESS) return false;
  DWORD type = 0, size = 0;
  bool ok = false;
  if (RegQueryValueExW(k, value, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
      (type == REG_SZ || type == REG_EXPAND_SZ) && size >= 2) {
    std::wstring buf(size / 2 + 1, L'\0');
    if (RegQueryValueExW(k, value, nullptr, &type, (LPBYTE)buf.data(), &size) == ERROR_SUCCESS) {
      buf.resize(size / 2);
      while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
      out = buf;
      ok = true;
    }
  }
  RegCloseKey(k);
  return ok;
}

bool FileExistsW(const std::wstring& p) {
  DWORD a = GetFileAttributesW(p.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring ToLowerW(std::wstring s) {
  for (auto& c : s) c = (wchar_t)towlower(c);
  return s;
}

std::wstring CleanIconPathW(std::wstring p) {
  if (p.size() >= 2 && p.front() == L'"') {
    size_t q = p.find(L'"', 1);
    if (q != std::wstring::npos) return p.substr(1, q - 1);
  }
  size_t comma = p.rfind(L',');
  if (comma != std::wstring::npos && comma + 1 < p.size()) {
    bool digits = true;
    for (size_t i = comma + 1; i < p.size(); i++)
      if (!iswdigit(p[i])) digits = false;
    if (digits) p = p.substr(0, comma);
  }
  return p;
}

// One HTTPS GET, following redirects, to a file and/or memory.
bool HttpGet(const wchar_t* host, const std::wstring& path, const wchar_t* headers, HANDLE outFile,
             std::string* mem, std::atomic<uint64_t>* got, std::atomic<uint64_t>* total,
             std::string& err) {
  bool ok = false;
  HINTERNET s = WinHttpOpen(L"FlowLock/1.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s) {
    err = "network stack failed to start";
    return false;
  }
  HINTERNET conn = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET req = conn ? WinHttpOpenRequestW(conn, L"GET", path.c_str(), nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             WINHTTP_FLAG_SECURE)
                       : nullptr;
  if (req) {
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    DWORD to = 30000;
    WinHttpSetOption(req, WINHTTP_OPTION_SEND_TIMEOUT, &to, sizeof(to));
    WinHttpSetOption(req, WINHTTP_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
    if (WinHttpSendRequest(req, headers ? headers : WINHTTP_NO_ADDITIONAL_HEADERS,
                           headers ? (DWORD)-1L : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr)) {
      DWORD status = 0, sz = sizeof(status);
      WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
      if (status == 200) {
        DWORD len = 0;
        sz = sizeof(len);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &len, &sz, WINHTTP_NO_HEADER_INDEX);
        if (total) total->store(len);
        ok = true;
        for (;;) {
          DWORD avail = 0;
          if (!WinHttpQueryDataAvailable(req, &avail)) {
            ok = false;
            err = "connection dropped mid-download";
            break;
          }
          if (avail == 0) break;
          std::vector<BYTE> buf(avail);
          DWORD rd = 0;
          if (!WinHttpReadData(req, buf.data(), avail, &rd)) {
            ok = false;
            err = "connection dropped mid-download";
            break;
          }
          if (rd == 0) continue;
          if (outFile != INVALID_HANDLE_VALUE) {
            DWORD wr = 0;
            if (!WriteFile(outFile, buf.data(), rd, &wr, nullptr) || wr != rd) {
              ok = false;
              err = "could not write the downloaded file";
              break;
            }
          } else if (mem) {
            mem->append((const char*)buf.data(), rd);
          }
          if (got) got->fetch_add(rd);
        }
      } else {
        err = "server answered HTTP " + std::to_string(status);
      }
    } else {
      err = "no connection";
    }
  } else {
    err = "no connection";
  }
  if (req) WinHttpCloseHandle(req);
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(s);
  return ok;
}

// Reads "key":"value" from flat JSON (enough for the GitHub release API).
bool JsonValue(const std::string& js, const std::string& key, size_t from, std::string& out) {
  std::string pat = "\"" + key + "\"";
  size_t p = js.find(pat, from);
  if (p == std::string::npos) return false;
  p = js.find(':', p + pat.size());
  if (p == std::string::npos) return false;
  p = js.find('"', p + 1);
  if (p == std::string::npos) return false;
  std::string v;
  size_t e = p + 1;
  while (e < js.size()) {
    if (js[e] == '\\' && e + 1 < js.size()) {
      v += js[e + 1];
      e += 2;
      continue;
    }
    if (js[e] == '"') break;
    v += js[e++];
  }
  if (e >= js.size()) return false;
  out = v;
  return true;
}

}  // namespace

TalkUInfo DetectTalkU() {
  TalkUInfo info;
  const wchar_t* kUninst = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
  struct Root { HKEY root; REGSAM sam; };
  const Root roots[4] = {{HKEY_CURRENT_USER, 0},
                         {HKEY_LOCAL_MACHINE, 0},
                         {HKEY_CURRENT_USER, KEY_WOW64_32KEY},
                         {HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY}};
  for (const auto& r : roots) {
    HKEY k;
    if (RegOpenKeyExW(r.root, kUninst, 0, KEY_READ | r.sam, &k) != ERROR_SUCCESS) continue;
    wchar_t name[256];
    for (DWORD idx = 0;; idx++) {
      DWORD n = 256;
      if (RegEnumKeyExW(k, idx, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
        break;
      std::wstring sub = std::wstring(kUninst) + L"\\" + name;
      std::wstring dn;
      if (!RegReadStrW(r.root, sub.c_str(), r.sam, L"DisplayName", dn)) continue;
      if (ToLowerW(dn).find(L"talku") == std::wstring::npos) continue;
      std::wstring ver;
      RegReadStrW(r.root, sub.c_str(), r.sam, L"DisplayVersion", ver);
      std::wstring cand;
      std::wstring icon;
      if (RegReadStrW(r.root, sub.c_str(), r.sam, L"DisplayIcon", icon)) {
        icon = CleanIconPathW(icon);
        std::wstring low = ToLowerW(icon);
        if (low.size() >= 9 && low.compare(low.size() - 9, 9, L"talku.exe") == 0)
          cand = icon;
        else {
          size_t sl = icon.find_last_of(L"\\/");
          if (sl != std::wstring::npos) cand = icon.substr(0, sl + 1) + L"talku.exe";
        }
      }
      if (cand.empty() || !FileExistsW(cand)) {
        std::wstring loc;
        if (RegReadStrW(r.root, sub.c_str(), r.sam, L"InstallLocation", loc) && !loc.empty()) {
          while (!loc.empty() && (loc.back() == L'\\' || loc.back() == L'/')) loc.pop_back();
          std::wstring c2 = loc + L"\\talku.exe";
          if (FileExistsW(c2)) cand = c2;
        }
      }
      if (!cand.empty() && FileExistsW(cand)) {
        info.installed = true;
        info.exe = cand;
        info.version = ver;
        RegCloseKey(k);
        return info;
      }
    }
    RegCloseKey(k);
  }
  // Fallback: common install folders (per-user and per-machine).
  wchar_t lad[MAX_PATH] = {0}, pf[MAX_PATH] = {0};
  GetEnvironmentVariableW(L"LOCALAPPDATA", lad, MAX_PATH);
  GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH);
  const std::wstring cands[3] = {std::wstring(lad) + L"\\Programs\\TalkU\\talku.exe",
                                 std::wstring(lad) + L"\\TalkU\\talku.exe",
                                 std::wstring(pf) + L"\\TalkU\\talku.exe"};
  for (const auto& c : cands)
    if (FileExistsW(c)) {
      info.installed = true;
      info.exe = c;
      return info;
    }
  return info;
}

bool FetchTalkURelease(TalkURelease& out, std::string& err) {
  std::string js;
  if (!HttpGet(L"api.github.com", L"/repos/xmope/TalkU/releases/latest",
               L"User-Agent: FlowLock\r\nAccept: application/vnd.github+json\r\n",
               INVALID_HANDLE_VALUE, &js, nullptr, nullptr, err)) {
    err = "could not reach GitHub (" + err + ")";
    return false;
  }
  size_t namePos = js.find("\"name\":\"TalkU.exe\"");
  if (namePos == std::string::npos) namePos = js.find("\"name\": \"TalkU.exe\"");
  if (namePos == std::string::npos) {
    err = "the official TalkU.exe asset was not found";
    return false;
  }
  std::string digest;
  if (!JsonValue(js, "digest", namePos, digest)) {
    err = "GitHub published no hash to check against";
    return false;
  }
  const std::string pfx = "sha256:";
  if (digest.rfind(pfx, 0) != 0 || digest.size() != pfx.size() + 64) {
    err = "unexpected hash format";
    return false;
  }
  out.sha256 = digest.substr(pfx.size());
  for (char& c : out.sha256) c = (char)tolower((unsigned char)c);
  if (!JsonValue(js, "browser_download_url", namePos, out.url)) {
    err = "no download link";
    return false;
  }
  const std::string base = "https://github.com/xmope/TalkU/releases/download/";
  if (out.url.rfind(base, 0) != 0) {
    err = "the download link is not the official project";
    return false;
  }
  JsonValue(js, "tag_name", 0, out.tag);
  return true;
}

bool DownloadTalkU(const TalkURelease& rel, const std::wstring& outFile,
                   std::atomic<uint64_t>* got, std::atomic<uint64_t>* total, std::string& err) {
  const std::string base = "https://github.com";
  if (rel.url.rfind(base + "/", 0) != 0) {
    err = "unexpected download host";
    return false;
  }
  std::wstring path = Widen(rel.url.substr(base.size()));
  HANDLE f = CreateFileW(outFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    err = "could not create the temp file";
    return false;
  }
  bool ok = HttpGet(L"github.com", path, L"User-Agent: FlowLock\r\n", f, nullptr, got, total, err);
  CloseHandle(f);
  if (!ok) DeleteFileW(outFile.c_str());
  return ok;
}

bool Sha256FileHex(const std::wstring& path, std::string& hexOut, std::string& err) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
    err = "hashing unavailable";
    return false;
  }
  DWORD hlen = 0, rlen = 0;
  BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hlen, sizeof(hlen), &rlen, 0);
  BCRYPT_HASH_HANDLE h = nullptr;
  bool ok = BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0;
  HANDLE f = INVALID_HANDLE_VALUE;
  if (ok) {
    f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, nullptr);
    ok = f != INVALID_HANDLE_VALUE;
  }
  std::vector<BYTE> hash(hlen);
  if (ok) {
    std::vector<BYTE> buf(1 << 20);
    for (;;) {
      DWORD rd = 0;
      if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr)) {
        ok = false;
        break;
      }
      if (rd == 0) break;
      if (BCryptHashData(h, buf.data(), rd, 0) != 0) {
        ok = false;
        break;
      }
    }
    ok = ok && BCryptFinishHash(h, hash.data(), hlen, 0) == 0;
  }
  if (ok) {
    static const char* d = "0123456789abcdef";
    hexOut.clear();
    for (BYTE b : hash) {
      hexOut += d[b >> 4];
      hexOut += d[b & 15];
    }
  } else if (err.empty()) {
    err = "could not hash the file";
  }
  if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
  if (h) BCryptDestroyHash(h);
  BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

std::wstring TalkUDownloadPath() {
  wchar_t tmp[MAX_PATH] = {0};
  GetTempPathW(MAX_PATH, tmp);
  return std::wstring(tmp) + L"TalkU-official-setup.exe";
}
