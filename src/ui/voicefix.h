#pragma once
#include <atomic>
#include <cstdint>
#include <string>

// Voice Fix tab: read-only detection of an installed TalkU (the separate
// Egyptian voice-chat tool) plus a verified downloader for its OFFICIAL
// installer. FlowLock never bundles or copies any TalkU file; it downloads
// only from the official GitHub project (xmope/TalkU) after the user presses
// the button, and runs TalkU's own installer visibly.

struct TalkUInfo {
  bool installed = false;
  std::wstring exe;      // full path to talku.exe
  std::wstring version;  // DisplayVersion when the installer recorded one
};
TalkUInfo DetectTalkU();

struct TalkURelease {
  std::string tag;     // e.g. "v3.0"
  std::string url;     // official browser_download_url (github.com/xmope/TalkU/...)
  std::string sha256;  // lowercase hex, from the digest GitHub publishes
};
bool FetchTalkURelease(TalkURelease& out, std::string& err);
bool DownloadTalkU(const TalkURelease& rel, const std::wstring& outFile,
                   std::atomic<uint64_t>* got, std::atomic<uint64_t>* total, std::string& err);
bool Sha256FileHex(const std::wstring& path, std::string& hexOut, std::string& err);
std::wstring TalkUDownloadPath();
