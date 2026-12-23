#pragma once
#include <string>
#include <vector>

// A zip reader for the app update, because the small update ships as a zip of
// the app's own files and nothing else. It reads the central directory (the only
// place the real sizes live), handles stored and deflated entries through
// Windows' own inflater (cabinet.dll, raw deflate), and refuses any entry that
// would land outside the folder it was told to unpack into. No third-party code.
namespace zipread {

struct Entry {
  std::string name;             // as stored, '/' separated
  unsigned long long size = 0;  // uncompressed bytes
  unsigned long long compSize = 0;
  unsigned short method = 0;    // 0 = stored, 8 = deflated
  unsigned long long localOff = 0;
};

// Reads the archive's directory. False when the file is not a zip this can read.
bool List(const std::wstring& zipFile, std::vector<Entry>& out, std::string& err);

// Unpacks every entry under root, creating folders as needed.
bool Extract(const std::wstring& zipFile, const std::wstring& root, std::string& err,
             int* files = nullptr, long long* bytes = nullptr);

}  // namespace zipread
