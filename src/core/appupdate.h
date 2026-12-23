#pragma once
#include <string>
#include <vector>

// Installing a small update: the zip carries the app's own files, never the
// installer and never the VPN runtime that ships beside them. The files are
// unpacked beside the install folder, the result is proven to start before
// anything is replaced, the previous copy is kept until the new build is
// actually up, and a build that never comes up is put back.
namespace appupdate {

// The files a small update may touch. Anything else in the archive is ignored,
// so a signed-but-wrong zip cannot overwrite the uninstaller or the runtime.
bool Allowed(const std::string& name);

// Unpacks, validates, swaps, and leaves the guard running. appPid is the process
// that must be gone before the new build is started.
bool Install(const std::wstring& zipPath, const std::wstring& installDir, const std::string& version,
             const std::wstring& relaunchArgs, unsigned long appPid, std::string& err);

// The same swap, through an elevated copy of the app when this process cannot
// write into the install folder itself.
bool InstallBest(const std::wstring& zipPath, const std::wstring& installDir, const std::string& version,
                 const std::wstring& relaunchArgs, unsigned long appPid, std::string& err);

// The new build calls this once its window is up: that is the proof the update
// landed, and it is what lets the previous copy go.
void FinishAfterLoad(const std::wstring& installDir);

// --update-guard: waits for the old process to exit, starts the new build, and
// puts the previous files back if it never comes up.
int RunGuard(const std::wstring& version);

// --apply-update: the same swap, run by an elevated copy of the app when the
// install folder is not writable from where the update was found.
int RunApply();

// The app's own folder: where FlowLock.exe lives, which is what gets replaced.
std::wstring SelfDir();
std::wstring SelfPath();

// True when this process may write into the install folder.
bool Writable(const std::wstring& dir);

// Puts the recorded previous files back and reports what happened. Used by the
// guard, and by the self-test on a folder it made itself.
bool Restore(const std::wstring& pendingJson, std::string& err);

// A version string as a folder name: "1.9.0" -> L"1.9.0".
std::wstring VersionDir(const std::string& version);

// Where the pending/failed records live (created if missing).
std::wstring StateDir();

}  // namespace appupdate
