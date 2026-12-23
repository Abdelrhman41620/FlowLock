#include "core/zipread.h"

#include <windows.h>
#include <compressapi.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "util.h"

#pragma comment(lib, "cabinet.lib")

namespace zipread {
namespace {

// A cap on what a small update may ever unpack to. The app itself is a couple of
// megabytes; anything near these numbers is not the file that was signed.
constexpr unsigned long long kMaxTotal = 512ull * 1024ull * 1024ull;
constexpr unsigned long long kMaxEntry = 64ull * 1024ull * 1024ull;

unsigned short U16(const unsigned char* p) { return (unsigned short)(p[0] | (p[1] << 8)); }
unsigned int U32(const unsigned char* p) {
  return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

bool ReadAll(const std::wstring& path, std::vector<unsigned char>& out, std::string& err) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    err = "cannot open the update file (" + std::to_string(GetLastError()) + ")";
    return false;
  }
  LARGE_INTEGER sz{};
  if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || (unsigned long long)sz.QuadPart > kMaxTotal) {
    CloseHandle(f);
    err = "the update file is empty or larger than an app update should be";
    return false;
  }
  out.resize((size_t)sz.QuadPart);
  DWORD got = 0;
  size_t done = 0;
  while (done < out.size()) {
    if (!ReadFile(f, out.data() + done, (DWORD)(out.size() - done), &got, nullptr) || got == 0) break;
    done += got;
  }
  CloseHandle(f);
  if (done != out.size()) {
    err = "the update file could not be read";
    return false;
  }
  return true;
}

// The central directory is the only place the real sizes live: a local header
// written while streaming carries zeros, so everything is planned from here.
bool Parse(const std::vector<unsigned char>& buf, std::vector<Entry>& out, std::string& err) {
  const unsigned char* b = buf.data();
  const size_t n = buf.size();
  if (n < 22) {
    err = "the update is not a zip";
    return false;
  }
  long long eocd = -1;
  const size_t stop = n > 66000 ? n - 66000 : 0;
  for (size_t i = n - 22;; i--) {
    if (U32(b + i) == 0x06054b50u) {
      eocd = (long long)i;
      break;
    }
    if (i == stop) break;
  }
  if (eocd < 0) {
    err = "the update is not a zip (no directory)";
    return false;
  }
  const size_t count = U16(b + eocd + 10);
  unsigned long long off = U32(b + eocd + 16);
  if (off == 0xffffffffull) {
    err = "the update archive is a zip64 file, which this reader does not take";
    return false;
  }
  out.clear();
  for (size_t i = 0; i < count; i++) {
    if (off + 46 > n || U32(b + off) != 0x02014b50u) {
      err = "the update archive has a broken directory";
      return false;
    }
    const unsigned short flags = U16(b + off + 8);
    Entry e;
    e.method = U16(b + off + 10);
    e.compSize = U32(b + off + 20);
    e.size = U32(b + off + 24);
    const size_t nameLen = U16(b + off + 28);
    const size_t extraLen = U16(b + off + 30);
    const size_t commentLen = U16(b + off + 32);
    e.localOff = U32(b + off + 42);
    if (off + 46 + nameLen > n) {
      err = "the update archive has a broken directory";
      return false;
    }
    e.name.assign((const char*)b + off + 46, nameLen);
    if (flags & 0x1) {
      err = "the update archive is encrypted";
      return false;
    }
    out.push_back(e);
    off += 46 + nameLen + extraLen + commentLen;
  }
  return true;
}

// Windows' own inflater: a zip entry's data is a raw deflate stream, which is
// exactly what cabinet.dll takes with MSZIP|RAW. No bundled zlib, no new
// dependency, and the size is known before a single byte is written.
// The compression API's algorithm parameter is spelled differently across SDK
// versions (an enum in some, a plain constant in others), so its type is taken
// from the function that takes it instead of being named here.
template <typename F>
struct FirstArg;
template <typename R, typename A, typename... Rest>
struct FirstArg<R (*)(A, Rest...)> {
  using type = A;
};
using Algorithm = FirstArg<decltype(&CreateDecompressor)>::type;

bool Inflate(const unsigned char* src, size_t srcLen, unsigned char* dst, size_t dstLen, std::string& err) {
  if (dstLen == 0) return true;
  DECOMPRESSOR_HANDLE d = nullptr;
  if (!CreateDecompressor(static_cast<Algorithm>(COMPRESS_ALGORITHM_MSZIP | COMPRESS_RAW), nullptr, &d) || !d) {
    err = "the update archive could not be unpacked (no decompressor)";
    return false;
  }
  SIZE_T out = 0;
  const BOOL ok = Decompress(d, src, (SIZE_T)srcLen, dst, (SIZE_T)dstLen, &out);
  CloseDecompressor(d);
  if (!ok || out != dstLen) {
    err = "the update archive could not be unpacked";
    return false;
  }
  return true;
}

// Never outside root: no absolute names, no drive letters, no "..".
bool Target(const std::wstring& root, const std::string& name, std::wstring& out, std::string& err) {
  std::string clean = name;
  for (char& c : clean)
    if (c == '\\') c = '/';
  if (clean.empty() || clean[0] == '/' || (clean.size() > 1 && clean[1] == ':')) {
    err = "the update carries an unsafe path: " + name;
    return false;
  }
  std::wstring full = root;
  size_t i = 0;
  while (i <= clean.size()) {
    const size_t j = clean.find('/', i);
    const std::string part = clean.substr(i, j == std::string::npos ? std::string::npos : j - i);
    i = (j == std::string::npos) ? clean.size() + 1 : j + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") {
      err = "the update carries an unsafe path: " + name;
      return false;
    }
    full += L"\\";
    full += Widen(part);
  }
  out = full;
  return true;
}

bool WriteFileAt(const std::wstring& path, const unsigned char* data, size_t len, std::string& err) {
  std::error_code ec;
  std::filesystem::path p(path);
  if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
  HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    err = "cannot write " + Narrow(path) + " (" + std::to_string(GetLastError()) + ")";
    return false;
  }
  size_t done = 0;
  DWORD put = 0;
  while (done < len) {
    if (!WriteFile(f, data + done, (DWORD)(len - done), &put, nullptr) || put == 0) {
      CloseHandle(f);
      err = "cannot write " + Narrow(path);
      return false;
    }
    done += put;
  }
  CloseHandle(f);
  return true;
}

}  // namespace

bool List(const std::wstring& zipFile, std::vector<Entry>& out, std::string& err) {
  std::vector<unsigned char> buf;
  if (!ReadAll(zipFile, buf, err)) return false;
  return Parse(buf, out, err);
}

bool Extract(const std::wstring& zipFile, const std::wstring& root, std::string& err, int* files,
             long long* bytes) {
  std::vector<unsigned char> buf;
  if (!ReadAll(zipFile, buf, err)) return false;
  std::vector<Entry> list;
  if (!Parse(buf, list, err)) return false;
  const unsigned char* b = buf.data();
  const size_t n = buf.size();
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(root), ec);
  int count = 0;
  long long total = 0;
  for (const Entry& e : list) {
    if (!e.name.empty() && (e.name.back() == '/' || e.name.back() == '\\')) continue;
    if (e.size > kMaxEntry) {
      err = "the update carries a file larger than it should: " + e.name;
      return false;
    }
    total += (long long)e.size;
    if ((unsigned long long)total > kMaxTotal) {
      err = "the update is larger than an app update should be";
      return false;
    }
    if (e.localOff + 30 > n || U32(b + e.localOff) != 0x04034b50u) {
      err = "the update archive has a broken entry: " + e.name;
      return false;
    }
    const size_t nameLen = U16(b + e.localOff + 26);
    const size_t extraLen = U16(b + e.localOff + 28);
    const size_t start = (size_t)e.localOff + 30 + nameLen + extraLen;
    if (start + e.compSize > n) {
      err = "the update archive is truncated: " + e.name;
      return false;
    }
    std::wstring out;
    if (!Target(root, e.name, out, err)) return false;
    const unsigned char* raw = b + start;
    if (e.method == 0) {
      if (e.compSize != e.size) {
        err = "the update archive has a stored entry with two sizes: " + e.name;
        return false;
      }
      if (!WriteFileAt(out, raw, (size_t)e.size, err)) return false;
    } else if (e.method == 8) {
      std::vector<unsigned char> plain((size_t)e.size);
      if (!Inflate(raw, (size_t)e.compSize, plain.data(), plain.size(), err)) return false;
      if (!WriteFileAt(out, plain.data(), plain.size(), err)) return false;
    } else {
      err = "the update uses a compression this app does not read (" + std::to_string(e.method) + "): " + e.name;
      return false;
    }
    count++;
  }
  if (files) *files = count;
  if (bytes) *bytes = total;
  return true;
}

}  // namespace zipread
