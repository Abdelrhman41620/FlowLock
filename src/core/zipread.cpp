#include "core/zipread.h"

#include <windows.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "util.h"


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

// A raw-deflate decoder (RFC 1951). It is here rather than in cabinet.dll
// because that API takes the cabinet format's framing around a stream, not the
// plain deflate a zip entry carries, and an updater that cannot read its own
// download is not an updater. No dependency, and the size is known before a byte
// is written, so an archive that lies about its size stops here.
namespace {

struct Bits {
  const unsigned char* p = nullptr;
  size_t n = 0, at = 0;
  unsigned buf = 0;
  int have = 0;

  // Deflate packs bits least-significant first.
  int Take(int need) {
    while (have < need) {
      if (at >= n) return -1;
      buf |= (unsigned)p[at++] << have;
      have += 8;
    }
    const int v = (int)(buf & ((1u << need) - 1u));
    buf >>= need;
    have -= need;
    return v;
  }
  // A stored block starts on a byte boundary: the rest of this byte is padding.
  void Align() {
    buf = 0;
    have = 0;
  }
};

struct Huffman {
  short count[16];
  short symbol[288];
};

// Canonical Huffman, decoded one bit at a time (the same shape as zlib's puff).
int Decode(Bits& b, const Huffman& h) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len <= 15; len++) {
    const int bit = b.Take(1);
    if (bit < 0) return -1;
    code |= bit;
    const int count = h.count[len];
    if (code - count < first) return h.symbol[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }
  return -1;
}

bool Build(Huffman& h, const short* lengths, int n) {
  for (int len = 0; len < 16; len++) h.count[len] = 0;
  for (int i = 0; i < n; i++) h.count[lengths[i]]++;
  if (h.count[0] == n) return true;  // no codes at all, which is legal for the distance table
  int left = 1;
  for (int len = 1; len < 16; len++) {
    left <<= 1;
    left -= h.count[len];
    if (left < 0) return false;  // over-subscribed
  }
  short offs[16] = {0};
  for (int len = 1; len < 15; len++) offs[len + 1] = (short)(offs[len] + h.count[len]);
  for (int i = 0; i < n; i++)
    if (lengths[i]) h.symbol[offs[lengths[i]]++] = (short)i;
  return true;
}

const short kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,  15,  17,  19,  23, 27,
                            31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const short kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                             2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const short kDistBase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,   25,
                             33,   49,   65,   97,   129,  193,   257,   385,   513,  769,
                             1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const short kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                              6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool InflateRaw(const unsigned char* src, size_t srcLen, unsigned char* dst, size_t dstLen, std::string& err) {
  Bits b;
  b.p = src;
  b.n = srcLen;
  size_t out = 0;
  bool last = false;
  while (!last) {
    const int finalBit = b.Take(1);
    const int type = b.Take(2);
    if (finalBit < 0 || type < 0) {
      err = "the update archive is truncated";
      return false;
    }
    last = finalBit == 1;
    if (type == 0) {
      b.Align();
      if (b.at + 4 > b.n) {
        err = "the update archive is truncated";
        return false;
      }
      const unsigned len = (unsigned)b.p[b.at] | ((unsigned)b.p[b.at + 1] << 8);
      const unsigned nlen = (unsigned)b.p[b.at + 2] | ((unsigned)b.p[b.at + 3] << 8);
      b.at += 4;
      if ((len ^ 0xffffu) != nlen) {
        err = "the update archive has a broken stored block";
        return false;
      }
      if (b.at + len > b.n || out + len > dstLen) {
        err = "the update archive is larger than it says";
        return false;
      }
      memcpy(dst + out, b.p + b.at, len);
      b.at += len;
      out += len;
      continue;
    }
    Huffman lit;
    Huffman dist;
    short lengths[320] = {0};
    if (type == 1) {
      for (int i = 0; i < 144; i++) lengths[i] = 8;
      for (int i = 144; i < 256; i++) lengths[i] = 9;
      for (int i = 256; i < 280; i++) lengths[i] = 7;
      for (int i = 280; i < 288; i++) lengths[i] = 8;
      if (!Build(lit, lengths, 288)) {
        err = "the update archive has a broken table";
        return false;
      }
      for (int i = 0; i < 30; i++) lengths[i] = 5;
      if (!Build(dist, lengths, 30)) {
        err = "the update archive has a broken table";
        return false;
      }
    } else if (type == 2) {
      const int nlen = b.Take(5);
      const int ndist = b.Take(5);
      const int ncode = b.Take(4);
      if (nlen < 0 || ndist < 0 || ncode < 0) {
        err = "the update archive is truncated";
        return false;
      }
      const int nl = nlen + 257;
      const int nd = ndist + 1;
      const int nc = ncode + 4;
      if (nl > 286 || nd > 30) {
        err = "the update archive has a broken table";
        return false;
      }
      static const short kOrder[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                       11, 4,  12, 3, 13, 2, 14, 1, 15};
      short codeLens[19] = {0};
      for (int i = 0; i < nc; i++) {
        const int v = b.Take(3);
        if (v < 0) {
          err = "the update archive is truncated";
          return false;
        }
        codeLens[kOrder[i]] = (short)v;
      }
      Huffman lencode;
      if (!Build(lencode, codeLens, 19)) {
        err = "the update archive has a broken table";
        return false;
      }
      int i = 0;
      while (i < nl + nd) {
        const int sym = Decode(b, lencode);
        if (sym < 0) {
          err = "the update archive has a broken table";
          return false;
        }
        if (sym < 16) {
          lengths[i++] = (short)sym;
          continue;
        }
        short len = 0;
        int rep = 0;
        if (sym == 16) {
          if (i == 0) {
            err = "the update archive has a broken table";
            return false;
          }
          len = lengths[i - 1];
          const int r = b.Take(2);
          if (r < 0) {
            err = "the update archive is truncated";
            return false;
          }
          rep = 3 + r;
        } else if (sym == 17) {
          const int r = b.Take(3);
          if (r < 0) {
            err = "the update archive is truncated";
            return false;
          }
          rep = 3 + r;
        } else {
          const int r = b.Take(7);
          if (r < 0) {
            err = "the update archive is truncated";
            return false;
          }
          rep = 11 + r;
        }
        if (i + rep > nl + nd) {
          err = "the update archive has a broken table";
          return false;
        }
        while (rep--) lengths[i++] = len;
      }
      if (!Build(lit, lengths, nl) || !Build(dist, lengths + nl, nd)) {
        err = "the update archive has a broken table";
        return false;
      }
    } else {
      err = "the update archive uses a block type this app does not read";
      return false;
    }
    for (;;) {
      const int sym = Decode(b, lit);
      if (sym < 0) {
        err = "the update archive could not be unpacked";
        return false;
      }
      if (sym < 256) {
        if (out >= dstLen) {
          err = "the update archive is larger than it says";
          return false;
        }
        dst[out++] = (unsigned char)sym;
        continue;
      }
      if (sym == 256) break;
      const int li = sym - 257;
      if (li >= 29) {
        err = "the update archive has a broken length code";
        return false;
      }
      int len = kLenBase[li];
      if (kLenExtra[li]) {
        const int e = b.Take(kLenExtra[li]);
        if (e < 0) {
          err = "the update archive is truncated";
          return false;
        }
        len += e;
      }
      const int ds = Decode(b, dist);
      if (ds < 0 || ds >= 30) {
        err = "the update archive has a broken distance code";
        return false;
      }
      int back = kDistBase[ds];
      if (kDistExtra[ds]) {
        const int e = b.Take(kDistExtra[ds]);
        if (e < 0) {
          err = "the update archive is truncated";
          return false;
        }
        back += e;
      }
      if ((size_t)back > out || out + (size_t)len > dstLen) {
        err = "the update archive refers to data it does not have";
        return false;
      }
      for (int k = 0; k < len; k++) dst[out] = dst[out - back], out++;
    }
  }
  if (out != dstLen) {
    err = "the update archive unpacked to the wrong size";
    return false;
  }
  return true;
}

}  // namespace

bool Inflate(const unsigned char* src, size_t srcLen, unsigned char* dst, size_t dstLen, std::string& err) {
  if (dstLen == 0) return true;
  return InflateRaw(src, srcLen, dst, dstLen, err);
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
