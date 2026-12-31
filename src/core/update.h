#pragma once
#include <string>

// Updating in place, the way the user asked for it: the app reads the feed,
// downloads the newer build, checks it, puts it in place and comes back. Nothing
// here touches a running game, a driver or the network path FlowLock manages; it
// writes files and starts what a person would have started.
//
// There are two shapes of download. The small one is a zip of the app's own
// files: the Electron-free equivalent for this app is that the installer, the
// VPN runtime and the driver package are never downloaded again, only the couple
// of megabytes that actually changed. The other is the installer, which is what
// a release without a small update falls back to.
//
// A download is only used when the feed's version, the file's size, its SHA-256
// and an ECDSA P-256 signature over that hash made with the release key all
// agree. The public half is compiled in, so a compromised site or GitHub account
// cannot push code to the machine.
namespace updater {

struct Info {
  bool ok = false;      // the feed answered and parsed
  std::string error;    // why not, when !ok
  // The feed exists and says it is not published: there is nothing on offer,
  // which is not the same thing as a check that failed.
  bool unpublished = false;
  std::string version;  // what the feed offers
  std::string url;      // absolute download URL of the installer
  // The same installer on the project's own site, when the feed names one. It is
  // tried only when the primary fails, and it is checked against the same hash
  // and signature, so a mirror can never hand us a different file.
  std::string mirror;
  std::string sha256;   // lowercase hex
  std::string sig;      // lowercase hex, raw r||s
  long long size = 0;
  // What changed in this version, as the release wrote it. Plain text, one
  // line per point, empty when the feed carries none.
  std::string notes;
  bool newer = false;   // version is newer than the one running
  // The small update: the app's own files and nothing else.
  bool hasApp = false;
  std::string appName;    // file name in the feed
  std::string appUrl;
  std::string appSha256;
  std::string appSig;
  long long appSize = 0;

  // What an update of this release would actually download.
  bool PrefersApp() const { return hasApp; }
  long long DownloadSize() const { return hasApp ? appSize : size; }
  std::string DownloadName() const { return hasApp ? appName : Name(); }
  std::string Name() const;
};

// Reads the feed. Network work only, a few hundred milliseconds when up. The
// answer is never taken from a cache: the request carries a fresh query string,
// no-cache headers, and WinHTTP's own cache is off for it.
Info Check(const std::string& currentVersion);

struct Result {
  bool ok = false;
  std::string error;
  std::wstring path;  // the verified file on disk
};

// Downloads the installer to %ProgramData%\FlowLock\update and verifies size,
// SHA-256 and signature. Never executes anything.
Result Fetch(const Info& info);

// Downloads the small update and verifies it the same way.
Result FetchApp(const Info& info, void (*progress)(long long got, long long total) = nullptr);

// Runs a verified installer silently and returns as soon as it is launched. The
// caller is expected to exit: the installer replaces the running executable.
bool Run(const std::wstring& setupPath, const std::wstring& appPath, std::string& err);

// Checks a file against a hash and a signature. Exposed for the test.
bool VerifyFile(const std::wstring& path, const std::string& sha256Hex, const std::string& sigHex,
                std::string& err);

// The SHA-256 of a file, lowercase hex.
bool Sha256OfFile(const std::wstring& path, std::string& hexOut, std::string& err);

// True when version a is newer than b ("1.5.2" against "1.5.1").
bool Newer(const std::string& a, const std::string& b);

// Where the feed lives, overridable with FLOWLOCK_UPDATE_BASE for tests.
std::wstring BaseUrl();

// %ProgramData%\FlowLock\update, created if missing: downloads, the record of a
// swap in progress, and the report of one that failed.
std::wstring UpdateDir();

// What the Updates row shows. Written by the update thread in main.cpp, read by
// the interface.
enum class Phase { Idle = 0, Checking, UpToDate, Ready, Downloading, Installing, Failed, Installed, CheckFailed };

struct Ui {
  Phase phase = Phase::Idle;
  std::string version;  // the version being offered, or the one that failed
  std::string error;
  long long size = 0;   // bytes this update will download
  long long got = 0;
  bool appOnly = false;
  std::string current;
  std::string notes;    // what changed in the version on offer
};

Ui GetUi();
void SetUi(const Ui& ui);

// Implemented in main.cpp: starts the check (and, when not manual, the install
// that follows it) or just the install, on a background thread.
void StartCheck(bool manual);
void StartInstall();

}  // namespace updater
