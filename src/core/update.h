#pragma once
#include <string>

// Updating in place, the way the user asked for it: the app reads the feed,
// downloads the installer for a newer version, checks it, runs it silently and
// comes back. Nothing here touches a running game, a driver or the network path
// FlowLock manages; it writes files and starts the same installer a person would.
//
// A download is only run when three things agree: the feed's version, the file's
// size, its SHA-256, and an ECDSA P-256 signature over that hash made with the
// release key. The public half is compiled in, so a compromised site or GitHub
// account cannot push code to the machine.
namespace updater {

struct Info {
  bool ok = false;        // the feed answered and parsed
  std::string error;      // why not, when !ok
  std::string version;    // what the feed offers
  std::string url;        // absolute download URL
  std::string sha256;     // lowercase hex
  std::string sig;        // lowercase hex, raw r||s
  long long size = 0;
  bool newer = false;     // version is newer than the one running
};

// Reads the feed. Network work only, a few hundred milliseconds when up.
Info Check(const std::string& currentVersion);

struct Result {
  bool ok = false;
  std::string error;
  std::wstring path;  // the verified installer on disk
};

// Downloads the installer to %ProgramData%\FlowLock\update and verifies size,
// SHA-256 and signature. Never executes anything.
Result Fetch(const Info& info);

// Runs a verified installer silently and returns as soon as it is launched. The
// caller is expected to exit: the installer replaces the running executable.
bool Run(const std::wstring& setupPath, const std::wstring& appPath, std::string& err);

// Checks a file against a hash and a signature. Exposed for the test.
bool VerifyFile(const std::wstring& path, const std::string& sha256Hex, const std::string& sigHex,
                std::string& err);

// True when version a is newer than b ("1.5.2" against "1.5.1").
bool Newer(const std::string& a, const std::string& b);

// Where the feed lives, overridable with FLOWLOCK_UPDATE_BASE for tests.
std::wstring BaseUrl();

}  // namespace updater
