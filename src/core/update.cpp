#include "core/update.h"
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <nlohmann/json.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

using nlohmann::json;

namespace updater {
namespace {

// The release key's public half, P-256, X and Y. The private half never leaves
// the release machine: an update that is not signed with it is refused, so a
// compromised web host or GitHub account cannot push code to an install.
const char* kPubX =
    "1d6916d3cdd0a7e51f08812ba8a1b4ea2d7150ea9cf071f0b4dc6d10eae982af";
const char* kPubY =
    "38a9f00263d2a1b96501700f66eb0079c7c0e4b32ac42662b22f0fff5cc94779";

const wchar_t* kDefaultBase = L"https://vyron-gg.web.app/flowlock/";

std::string Narrow(const std::wstring& w) {
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s((size_t)(n > 0 ? n : 0), '\0');
  if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

std::wstring Widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
  return w;
}

std::string Lower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

std::string Hex(const BYTE* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  s.reserve(n * 2);
  for (size_t i = 0; i < n; i++) {
    s.push_back(d[p[i] >> 4]);
    s.push_back(d[p[i] & 0xf]);
  }
  return s;
}

bool FromHex(const std::string& hex, std::vector<BYTE>& out) {
  if (hex.size() % 2) return false;
  out.clear();
  out.reserve(hex.size() / 2);
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < hex.size(); i += 2) {
    const int a = nib(hex[i]), b = nib(hex[i + 1]);
    if (a < 0 || b < 0) return false;
    out.push_back((BYTE)((a << 4) | b));
  }
  return true;
}

// One GET, following redirects. http:// is only for the local test feed; the
// real feed is https.
bool HttpGet(const std::wstring& url, std::string* mem, const std::wstring& outFile, long long* got,
             std::string& err, bool noCache = false,
             void (*progress)(long long got, long long total) = nullptr) {
  const size_t scheme = url.find(L"://");
  if (scheme == std::wstring::npos) {
    err = "bad url";
    return false;
  }
  const bool secure = Lower(Narrow(url.substr(0, scheme))) == "https";
  const size_t slash = url.find(L'/', scheme + 3);
  const std::wstring host = url.substr(scheme + 3, slash == std::wstring::npos ? std::wstring::npos : slash - scheme - 3);
  const std::wstring path = slash == std::wstring::npos ? L"/" : url.substr(slash);
  if (host.empty()) {
    err = "bad url";
    return false;
  }
  bool ok = false;
  // The test feed is a listener on this machine, and a machine with a proxy
  // configured (a runner image can have one) sends even loopback through it,
  // which is how the local feed test ended in "no connection". Loopback goes
  // direct; everything else keeps the system's proxy settings.
  // The url may carry a port, which is how the test feed names its listener; the
  // host handed to WinHttpConnect must not include it, or the connect fails with
  // ERROR_INVALID_PARAMETER (87) before a single byte is sent.
  std::wstring hostOnly = host;
  INTERNET_PORT port = secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
  const size_t colon = host.find(L':');
  if (colon != std::wstring::npos) {
    hostOnly = host.substr(0, colon);
    const int p = _wtoi(host.c_str() + colon + 1);
    if (p > 0 && p < 65536) port = (INTERNET_PORT)p;
  }
  const bool loopback =
      hostOnly == L"127.0.0.1" || hostOnly == L"localhost" || hostOnly == L"::1" || hostOnly == L"[::1]";
  HINTERNET s = WinHttpOpen(L"FlowLock-update",
                            loopback ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s) {
    err = "network stack failed to start (" + std::to_string(GetLastError()) + ")";
    return false;
  }
  // Timeouts belong on the session, not on the request: setting them per request
  // is what answered ERROR_INVALID_PARAMETER (87) on the Windows runner.
  WinHttpSetTimeouts(s, loopback ? 5000 : 15000, loopback ? 5000 : 15000, loopback ? 5000 : 15000,
                     loopback ? 5000 : 15000);
  HINTERNET conn = WinHttpConnect(s, hostOnly.c_str(), port, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(conn, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)
                       : nullptr;
  if (!req) {
    err = "cannot build the request (" + std::to_string(GetLastError()) + ") " + Narrow(url);
  } else {
    // Follow a redirect, never downgrade: a feed that redirects to plain http
    // would let anything on the path hand us a manifest, and the signature only
    // covers the payload, not the address it came from.
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    // A release published a minute ago has to be found on the next press: the
    // URL carries a fresh query string, and the request itself asks anything
    // between here and the host not to answer from a copy.
    const wchar_t* headers = noCache ? L"Cache-Control: no-cache\r\nPragma: no-cache\r\n"
                                     : WINHTTP_NO_ADDITIONAL_HEADERS;
    const DWORD headerLen = noCache ? (DWORD)-1L : 0;
    if (!WinHttpSendRequest(req, headers, headerLen, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
      err = "send failed (" + std::to_string(GetLastError()) + ") " + Narrow(url);
    } else if (!WinHttpReceiveResponse(req, nullptr)) {
      err = "receive failed (" + std::to_string(GetLastError()) + ") " + Narrow(url);
    } else {
      DWORD status = 0, sz = sizeof(status);
      WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                          &status, &sz, WINHTTP_NO_HEADER_INDEX);
      if (status == 200) {
        ok = true;
        HANDLE f = INVALID_HANDLE_VALUE;
        if (!outFile.empty()) {
          f = CreateFileW(outFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
          if (f == INVALID_HANDLE_VALUE) {
            err = "cannot write the download";
            ok = false;
          }
        }
        while (ok) {
          DWORD avail = 0;
          if (!WinHttpQueryDataAvailable(req, &avail)) {
            err = "connection dropped mid-download";
            ok = false;
            break;
          }
          if (avail == 0) break;
          std::vector<BYTE> buf(avail);
          DWORD rd = 0;
          if (!WinHttpReadData(req, buf.data(), avail, &rd)) {
            err = "connection dropped mid-download";
            ok = false;
            break;
          }
          if (rd == 0) continue;
          if (f != INVALID_HANDLE_VALUE) {
            DWORD wr = 0;
            if (!WriteFile(f, buf.data(), rd, &wr, nullptr) || wr != rd) {
              err = "cannot write the download";
              ok = false;
              break;
            }
          } else if (mem) {
            mem->append((const char*)buf.data(), rd);
          }
          if (got) *got += rd;
          if (progress) progress(got ? *got : 0, 0);
        }
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
      } else {
        err = "server answered HTTP " + std::to_string(status);
      }
    }
  }
  if (req) WinHttpCloseHandle(req);
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(s);
  return ok;
}

bool Sha256File(const std::wstring& path, std::string& hexOut, std::string& err) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  bool ok = false;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
    DWORD hlen = 0, cb = 0;
    if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hlen, sizeof(hlen), &cb, 0) == 0 &&
        BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
      HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
      if (f != INVALID_HANDLE_VALUE) {
        std::vector<BYTE> buf(64 * 1024);
        DWORD rd = 0;
        ok = true;
        while (ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr) && rd > 0) {
          if (BCryptHashData(h, buf.data(), rd, 0) != 0) {
            ok = false;
            break;
          }
        }
        CloseHandle(f);
      } else {
        err = "cannot read the download";
      }
      if (ok) {
        std::vector<BYTE> hash(hlen);
        if (BCryptFinishHash(h, hash.data(), hlen, 0) == 0) {
          hexOut = Hex(hash.data(), hash.size());
        } else {
          ok = false;
          err = "hashing failed";
        }
      }
    } else {
      err = "hashing unavailable";
    }
  } else {
    err = "hashing unavailable";
  }
  if (h) BCryptDestroyHash(h);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

// ECDSA P-256 over the SHA-256 of the file, signature as raw r||s.
bool EcdsaOk(const std::string& sha256Hex, const std::string& sigHex, std::string& err) {
  std::vector<BYTE> digest, sig, x, y;
  if (!FromHex(sha256Hex, digest) || digest.size() != 32) {
    err = "bad hash";
    return false;
  }
  if (!FromHex(sigHex, sig) || sig.size() != 64) {
    err = "bad signature length";
    return false;
  }
  if (!FromHex(kPubX, x) || !FromHex(kPubY, y) || x.size() != 32 || y.size() != 32) {
    err = "bad public key";
    return false;
  }
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_KEY_HANDLE key = nullptr;
  bool ok = false;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) == 0) {
    BCRYPT_ECCKEY_BLOB hdr{};
    hdr.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    hdr.cbKey = 32;
    std::vector<BYTE> blob(sizeof(hdr) + 64);
    memcpy(blob.data(), &hdr, sizeof(hdr));
    memcpy(blob.data() + sizeof(hdr), x.data(), 32);
    memcpy(blob.data() + sizeof(hdr) + 32, y.data(), 32);
    if (BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob.data(), (ULONG)blob.size(), 0) == 0) {
      const NTSTATUS st = BCryptVerifySignature(key, nullptr, digest.data(), (ULONG)digest.size(), sig.data(),
                                                (ULONG)sig.size(), 0);
      ok = st == 0;
      if (!ok) err = "signature does not match (0x" + Hex((const BYTE*)&st, sizeof(st)) + ")";
    } else {
      err = "cannot import the release key";
    }
  } else {
    err = "signature checking unavailable";
  }
  if (key) BCryptDestroyKey(key);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

std::wstring UpdateDirPath() {
  std::wstring dir;
  PWSTR p = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &p))) {
    dir = std::wstring(p) + L"\\FlowLock\\update";
    CoTaskMemFree(p);
  } else {
    dir = L"C:\\ProgramData\\FlowLock\\update";
  }
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(dir), ec);
  return dir;
}

}  // namespace

std::wstring UpdateDir() { return UpdateDirPath(); }

bool Sha256OfFile(const std::wstring& path, std::string& hexOut, std::string& err) {
  return Sha256File(path, hexOut, err);
}

std::string Info::Name() const {
  const size_t slash = url.find_last_of('/');
  if (slash == std::string::npos || slash + 1 >= url.size()) return std::string();
  std::string name = url.substr(slash + 1);
  const size_t q = name.find('?');
  if (q != std::string::npos) name = name.substr(0, q);
  return name;
}

std::wstring BaseUrl() {
  wchar_t buf[512];
  const DWORD n = GetEnvironmentVariableW(L"FLOWLOCK_UPDATE_BASE", buf, 512);
  if (n > 0 && n < 512) {
    std::wstring s(buf, n);
    // An override is for the test feed on this machine. Anything else has to be
    // https, because the whole point of the signature is that the payload can
    // be checked whatever carried it - but an address that is not the site is
    // not something to follow silently.
    const bool loopback = s.rfind(L"http://127.0.0.1", 0) == 0 || s.rfind(L"http://localhost", 0) == 0;
    if (!loopback && s.rfind(L"https://", 0) != 0) return kDefaultBase;
    if (!s.empty() && s.back() != L'/') s += L'/';
    return s;
  }
  return kDefaultBase;
}

// A version string arrives from the feed and ends up inside a file name. Only
// the characters a version can contain survive; anything else is dropped, so a
// manifest cannot steer the write somewhere else.
std::string PathSafe(const std::string& v) {
  std::string out;
  for (char c : v) {
    const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' ||
                    c == '-' || c == '_';
    if (ok) out.push_back(c);
    if (out.size() >= 32) break;
  }
  return out.empty() ? std::string("update") : out;
}

bool Newer(const std::string& a, const std::string& b) {
  auto part = [](const std::string& s, size_t& i) {
    long long v = 0;
    while (i < s.size() && isdigit((unsigned char)s[i])) v = v * 10 + (s[i++] - '0');
    while (i < s.size() && s[i] != '.') i++;
    if (i < s.size()) i++;
    return v;
  };
  size_t ia = 0, ib = 0;
  for (int k = 0; k < 4; k++) {
    const long long va = part(a, ia), vb = part(b, ib);
    if (va != vb) return va > vb;
  }
  return false;
}

Info Check(const std::string& currentVersion) {
  Info info;
  std::string body, err;
  // A different URL on every press, so a host or a CDN in between cannot hand
  // back the manifest it served a minute ago.
  const std::wstring feed = BaseUrl() + L"version.json?t=" + std::to_wstring(GetTickCount64());
  if (!HttpGet(feed, &body, std::wstring(), nullptr, err, true)) {
    info.error = err;
    return info;
  }
  json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) {
    info.error = "feed is not JSON";
    return info;
  }
  if (j.contains("published") && j["published"].is_boolean() && !j["published"].get<bool>()) {
    info.error = "feed is not published";
    info.unpublished = true;
    return info;
  }
  info.version = j.value("version", std::string());
  info.sha256 = Lower(j.value("sha256", std::string()));
  info.sig = Lower(j.value("sig", std::string()));
  info.size = j.value("size", (long long)0);
  // Release notes: a string with newlines, or an array of lines. Display only,
  // so it is kept as text and never interpreted.
  if (j.contains("notes")) {
    const json& n = j["notes"];
    if (n.is_string()) {
      info.notes = n.get<std::string>();
    } else if (n.is_array()) {
      for (const json& line : n) {
        if (!line.is_string()) continue;
        if (!info.notes.empty()) info.notes += "\n";
        info.notes += line.get<std::string>();
      }
    }
    while (!info.notes.empty() && (info.notes.back() == '\n' || info.notes.back() == '\r'))
      info.notes.pop_back();
  }
  std::string file = j.value("file", std::string());
  if (info.version.empty() || info.sha256.empty() || file.empty()) {
    info.error = "feed is missing version, sha256 or file";
    return info;
  }
  auto resolve = [](std::string f) -> std::string {
    if (f.rfind("http", 0) == 0) return f;
    if (!f.empty() && f.front() == '/') f.erase(f.begin());
    return Narrow(BaseUrl()) + f;
  };
  info.url = resolve(file);
  // The feed may name the same file on the project's own site. A release asset
  // can disappear - it happened, and the download button went to a 404 - so the
  // second address is carried here and tried only if the first one fails.
  const std::string mirrorFile = j.value("mirror", std::string());
  if (!mirrorFile.empty()) info.mirror = resolve(mirrorFile);
  // The small update, when the release has one: the app's own files, no
  // installer and no runtime. Written as an "app" object or as flat app_*
  // fields; either way it needs its own hash and signature, because it is code
  // that will run on the machine exactly like the installer would.
  std::string appFile, appSha, appSig;
  long long appSize = 0;
  if (j.contains("app") && j["app"].is_object()) {
    const json& a = j["app"];
    appFile = a.value("file", std::string());
    appSha = Lower(a.value("sha256", std::string()));
    appSig = Lower(a.value("sig", std::string()));
    appSize = a.value("size", (long long)0);
  } else {
    appFile = j.value("app_file", std::string());
    appSha = Lower(j.value("app_sha256", std::string()));
    appSig = Lower(j.value("app_sig", std::string()));
    appSize = j.value("app_size", (long long)0);
  }
  if (!appFile.empty() && !appSha.empty() && !appSig.empty()) {
    info.hasApp = true;
    info.appUrl = resolve(appFile);
    const size_t slash = info.appUrl.find_last_of('/');
    info.appName = slash == std::string::npos ? info.appUrl : info.appUrl.substr(slash + 1);
    info.appSha256 = appSha;
    info.appSig = appSig;
    info.appSize = appSize;
  }
  info.ok = true;
  info.newer = Newer(info.version, currentVersion);
  return info;
}

bool VerifyFile(const std::wstring& path, const std::string& sha256Hex, const std::string& sigHex,
                std::string& err) {
  std::string have;
  if (!Sha256File(path, have, err)) return false;
  if (Lower(sha256Hex) != have) {
    err = "hash mismatch";
    return false;
  }
  if (sigHex.empty()) {
    err = "the feed carries no signature";
    return false;
  }
  return EcdsaOk(have, sigHex, err);
}

Result Fetch(const Info& info) {
  Result r;
  const std::wstring dir = UpdateDirPath();
  const std::wstring finalPath = dir + L"\\FlowLock-" + Widen(PathSafe(info.version)) + L"-setup.exe";
  const std::wstring partPath = finalPath + L".part";
  long long got = 0;
  // One address, tried the same way whichever one it is: the size, the hash and
  // the signature decide, not the host. A primary that fails falls through to
  // the mirror the feed names.
  auto tryOne = [&](const std::string& address) -> bool {
    if (address.empty()) return false;
    got = 0;
    if (!HttpGet(Widen(address), nullptr, partPath, &got, r.error)) {
      DeleteFileW(partPath.c_str());
      return false;
    }
    if (info.size > 0 && got != info.size) {
      r.error = "size mismatch (" + std::to_string(got) + " of " + std::to_string(info.size) + ")";
      DeleteFileW(partPath.c_str());
      return false;
    }
    if (!VerifyFile(partPath, info.sha256, info.sig, r.error)) {
      DeleteFileW(partPath.c_str());
      return false;
    }
    return true;
  };
  if (!tryOne(info.url) && (info.mirror.empty() || info.mirror == info.url || !tryOne(info.mirror))) {
    return r;
  }
  DeleteFileW(finalPath.c_str());
  if (!MoveFileW(partPath.c_str(), finalPath.c_str())) {
    r.error = "cannot keep the download";
    DeleteFileW(partPath.c_str());
    return r;
  }
  r.ok = true;
  r.path = finalPath;
  return r;
}

bool Run(const std::wstring& setupPath, const std::wstring& appPath, std::string& err) {
  wchar_t comspec[MAX_PATH] = L"";
  if (!GetEnvironmentVariableW(L"ComSpec", comspec, MAX_PATH)) wcscpy_s(comspec, L"C:\\Windows\\System32\\cmd.exe");
  // cmd waits for the installer to finish and then starts FlowLock again. Both
  // run with this process's elevated token, so no UAC prompt appears, and the
  // installer can replace the executable because this process is about to exit.
  std::wstring line = std::wstring(L"\"") + comspec + L"\" /c start \"\" /wait \"" + setupPath +
                      L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS & start \"\" \"" + appPath +
                      L"\"";
  std::vector<wchar_t> buf(line.begin(), line.end());
  buf.push_back(0);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(comspec, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    err = "cannot start the installer (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
}

/**
 * The small update: the same checks as the installer, over a file that carries
 * the app's own files and nothing else.
 */
Result FetchApp(const Info& info, void (*progress)(long long got, long long total)) {
  Result r;
  if (!info.hasApp) {
    r.error = "the release has no small update";
    return r;
  }
  const std::wstring dir = UpdateDirPath();
  const std::wstring finalPath = dir + L"\\FlowLock-" + Widen(PathSafe(info.version)) + L"-app.zip";
  const std::wstring partPath = finalPath + L".part";
  long long got = 0;
  std::string err;
  // The same download, with the byte count handed to the row that shows it.
  if (!HttpGet(Widen(info.appUrl), nullptr, partPath, &got, err, true, progress)) {
    DeleteFileW(partPath.c_str());
    r.error = err;
    return r;
  }
  if (info.appSize > 0 && got != info.appSize) {
    r.error = "size mismatch (" + std::to_string(got) + " of " + std::to_string(info.appSize) + ")";
    DeleteFileW(partPath.c_str());
    return r;
  }
  if (!VerifyFile(partPath, info.appSha256, info.appSig, r.error)) {
    DeleteFileW(partPath.c_str());
    return r;
  }
  DeleteFileW(finalPath.c_str());
  if (!MoveFileW(partPath.c_str(), finalPath.c_str())) {
    r.error = "cannot keep the download";
    DeleteFileW(partPath.c_str());
    return r;
  }
  r.ok = true;
  r.path = finalPath;
  return r;
}

namespace {
std::mutex g_uiMutex;
Ui g_ui;
}  // namespace

Ui GetUi() {
  std::lock_guard<std::mutex> lk(g_uiMutex);
  return g_ui;
}

void SetUi(const Ui& ui) {
  std::lock_guard<std::mutex> lk(g_uiMutex);
  g_ui = ui;
}

}  // namespace updater
