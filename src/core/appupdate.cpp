#include "core/appupdate.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "config.h"
#include "core/update.h"
#include "core/zipread.h"
#include "nlohmann/json.hpp"
#include "util.h"

using nlohmann::json;

namespace appupdate {
namespace {

const wchar_t* kOldSuffix = L".fl-old";
const wchar_t* kBadSuffix = L".fl-bad";

// The whole of what a small update may replace: the app's own files. The
// installer, the uninstaller and the VPN runtime beside them are not in here,
// so an archive that carries one of them is ignored rather than obeyed.
const char* const kAllowed[] = {"FlowLock.exe", "WinDivert.dll", "WinDivert64.sys",
                                "LICENSE", "README.md", "relays-seed.txt"};

struct Plan {
  std::wstring src;     // staged file
  std::wstring path;    // where it belongs
  std::wstring backup;  // where the previous copy is kept
  bool movedAside = false;
  bool placed = false;
};

std::wstring Join(const std::wstring& a, const std::wstring& b) {
  if (a.empty()) return b;
  if (a.back() == L'\\') return a + b;
  return a + L"\\" + b;
}

bool Exists(const std::wstring& p) {
  return !p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool ReadText(const std::wstring& path, std::string& out) {
  std::ifstream f(std::filesystem::path(path), std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

bool WriteText(const std::wstring& path, const std::string& text) {
  std::ofstream f(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.write(text.data(), (std::streamsize)text.size());
  return (bool)f;
}

std::string Now() {
  char buf[32] = {0};
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  gmtime_s(&tm, &t);
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

bool TestMode() {
  wchar_t buf[8] = L"";
  const DWORD n = GetEnvironmentVariableW(L"FLOWLOCK_UPDATE_TEST", buf, 8);
  return n > 0 && buf[0] == L'1';
}

bool SameBytes(const std::wstring& a, const std::wstring& b) {
  std::error_code ec;
  const auto sa = std::filesystem::file_size(std::filesystem::path(a), ec);
  if (ec) return false;
  const auto sb = std::filesystem::file_size(std::filesystem::path(b), ec);
  if (ec || sa != sb) return false;
  std::string ha, hb, err;
  if (!updater::Sha256OfFile(a, ha, err)) return false;
  if (!updater::Sha256OfFile(b, hb, err)) return false;
  return ha == hb;
}

// Starts an exe with a command line, without a console, in its own folder.
bool Start(const std::wstring& exe, const std::wstring& args, const std::wstring& dir,
           PROCESS_INFORMATION& pi) {
  if (!Exists(exe)) return false;
  std::wstring line = L"\"" + exe + L"\"";
  if (!args.empty()) line += L" " + args;
  std::vector<wchar_t> buf(line.begin(), line.end());
  buf.push_back(0);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  pi = {};
  const std::wstring cwd = dir.empty() ? std::wstring() : dir;
  if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                      cwd.empty() ? nullptr : cwd.c_str(), &si, &pi))
    return false;
  CloseHandle(pi.hThread);
  pi.hThread = nullptr;
  return true;
}

// Runs the unpacked build once, in the folder it was unpacked into, and reads
// the version it says it is. Nothing is replaced until this has answered: a
// truncated download or a zip of something else cannot reach the install.
bool Probe(const std::wstring& exe, const std::wstring& outFile, std::string& version, std::string& err) {
  DeleteFileW(outFile.c_str());
  const std::wstring args = L"--probe-version=\"" + outFile + L"\"";
  std::wstring line = L"\"" + exe + L"\" " + args;
  std::vector<wchar_t> buf(line.begin(), line.end());
  buf.push_back(0);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  const std::wstring cwd = std::filesystem::path(exe).parent_path().wstring();
  if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, cwd.c_str(),
                      &si, &pi)) {
    err = "the new build could not be started (" + std::to_string(GetLastError()) + ")";
    return false;
  }
  const DWORD waited = WaitForSingleObject(pi.hProcess, 60000);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (waited != WAIT_OBJECT_0) {
    err = "the new build did not answer";
    return false;
  }
  if (code != 0) {
    err = "the new build exited with " + std::to_string(code);
    return false;
  }
  std::string text;
  if (!ReadText(outFile, text)) {
    err = "the new build said nothing about itself";
    return false;
  }
  static const char kPrefix[] = "FLOWLOCK_PROBE version=";
  const size_t at = text.find(kPrefix);
  if (at == std::string::npos) {
    err = "the new build did not identify itself";
    return false;
  }
  // The version starts right after the marker, and its length comes from the
  // marker itself so a miscount cannot make a good build look like another one.
  const size_t from = at + sizeof(kPrefix) - 1;
  size_t end = from;
  while (end < text.size() && text[end] != ' ' && text[end] != '\r' && text[end] != '\n') end++;
  version = text.substr(from, end - from);
  if (version.empty()) {
    err = "the new build reported no version";
    return false;
  }
  return true;
}

void RemoveTree(const std::wstring& dir) {
  if (dir.empty()) return;
  std::error_code ec;
  std::filesystem::remove_all(std::filesystem::path(dir), ec);
}

// Everything a finished or abandoned update leaves behind: the previous copies,
// the builds that were rolled back, and the staging folders. A file still held
// by a running process refuses to go, which is why this is retried.
void Sweep(const std::wstring& dir, int tries, int sleepMs) {
  for (int i = 0; i < tries; i++) {
    bool any = false;
    std::error_code ec;
    for (const auto& ent : std::filesystem::directory_iterator(std::filesystem::path(dir), ec)) {
      const std::wstring name = ent.path().filename().wstring();
      const bool stale = name.size() > 8 && (name.compare(name.size() - 7, 7, kOldSuffix) == 0 ||
                                             name.compare(name.size() - 7, 7, kBadSuffix) == 0);
      const bool stage = name.rfind(L".fl-update-", 0) == 0;
      if (!stale && !stage) continue;
      any = true;
      std::error_code ec2;
      if (ent.is_directory(ec2)) {
        std::filesystem::remove_all(ent.path(), ec2);
      } else {
        DeleteFileW(ent.path().wstring().c_str());
      }
    }
    if (!any) return;
    Sleep((DWORD)sleepMs);
  }
}

void SweepLater(const std::wstring& dir) {
  std::thread([dir]() { Sweep(dir, 40, 250); }).detach();
}

bool WritePending(const std::wstring& pendingPath, const json& j) {
  return WriteText(pendingPath, j.dump(2));
}

}  // namespace

bool Allowed(const std::string& name) {
  for (const char* a : kAllowed)
    if (name == a) return true;
  return false;
}

std::wstring VersionDir(const std::string& version) {
  std::wstring out;
  for (char c : version) {
    const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' ||
                    c == '-' || c == '_';
    out.push_back(ok ? (wchar_t)c : L'_');
  }
  return out;
}

std::wstring StateDir() { return updater::UpdateDir(); }

std::wstring SelfPath() {
  wchar_t self[MAX_PATH] = L"";
  const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
  return n ? std::wstring(self, n) : std::wstring();
}

std::wstring SelfDir() {
  const std::wstring self = SelfPath();
  const size_t at = self.find_last_of(L'\\');
  return at == std::wstring::npos ? std::wstring() : self.substr(0, at);
}

bool Writable(const std::wstring& dir) {
  if (dir.empty()) return false;
  const std::wstring probe = Join(dir, L".fl-write-" + std::to_wstring(GetTickCount64()));
  HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  CloseHandle(h);
  return true;
}

bool Install(const std::wstring& zipPath, const std::wstring& installDir, const std::string& version,
             const std::wstring& relaunchArgs, unsigned long appPid, std::string& err) {
  if (installDir.empty()) {
    err = "there is no install folder to update";
    return false;
  }
  if (version.empty()) {
    err = "the feed names no version";
    return false;
  }
  if (!Exists(zipPath)) {
    err = "the update is not on disk";
    return false;
  }
  const std::wstring stage = Join(installDir, L".fl-update-" + VersionDir(version));
  RemoveTree(stage);
  int files = 0;
  long long bytes = 0;
  if (!zipread::Extract(zipPath, stage, err, &files, &bytes)) {
    RemoveTree(stage);
    return false;
  }
  const std::wstring stagedExe = Join(stage, L"FlowLock.exe");
  if (!Exists(stagedExe)) {
    RemoveTree(stage);
    err = "the update carries no FlowLock.exe";
    return false;
  }
  std::string built;
  if (!Probe(stagedExe, Join(stage, L"probe.txt"), built, err)) {
    RemoveTree(stage);
    return false;
  }
  if (built != version) {
    err = "the update is version " + built + ", the feed says " + version;
    RemoveTree(stage);
    return false;
  }

  // What actually has to move. A file that already is this build is left where
  // it is: WinDivert64.sys is held by the loaded driver, and rewriting it would
  // fail the whole swap for a file that did not change.
  std::vector<Plan> plan;
  std::error_code ec;
  for (const auto& ent : std::filesystem::directory_iterator(std::filesystem::path(stage), ec)) {
    std::error_code ec2;
    if (!ent.is_regular_file(ec2)) continue;
    const std::wstring name = ent.path().filename().wstring();
    if (!Allowed(Narrow(name))) continue;
    Plan p;
    p.src = ent.path().wstring();
    p.path = Join(installDir, name);
    p.backup = p.path + kOldSuffix;
    if (Exists(p.path) && SameBytes(p.path, p.src)) continue;
    plan.push_back(p);
  }
  if (plan.empty()) {
    RemoveTree(stage);
    return true;
  }

  const std::wstring pendingPath = Join(StateDir(), L"pending.json");
  json pending;
  pending["version"] = version;
  pending["dir"] = Narrow(installDir);
  pending["args"] = Narrow(relaunchArgs);
  pending["pid"] = (unsigned long long)appPid;
  pending["at"] = Now();
  pending["files"] = json::array();
  for (const Plan& p : plan) {
    pending["files"].push_back(
        json{{"name", Narrow(std::filesystem::path(p.path).filename().wstring())},
             {"path", Narrow(p.path)},
             {"backup", Narrow(p.backup)}});
  }
  if (!WritePending(pendingPath, pending)) {
    RemoveTree(stage);
    err = "the update could not record what it is about to replace";
    return false;
  }

  // The guard is started from the build that is still on disk, before anything
  // moves: it is what puts the old files back if the new build never comes up.
  PROCESS_INFORMATION guard{};
  const std::wstring selfExe = Join(installDir, L"FlowLock.exe");
  if (!Start(selfExe, L"--update-guard=" + Widen(version), installDir, guard)) {
    DeleteFileW(pendingPath.c_str());
    RemoveTree(stage);
    err = "the update guard could not be started (" + std::to_string(GetLastError()) + ")";
    return false;
  }
  if (guard.hProcess) CloseHandle(guard.hProcess);

  size_t done = 0;
  DWORD swapError = 0;
  for (; done < plan.size(); done++) {
    Plan& p = plan[done];
    DeleteFileW(p.backup.c_str());
    if (Exists(p.path)) {
      if (!MoveFileExW(p.path.c_str(), p.backup.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        swapError = GetLastError();
        break;
      }
      p.movedAside = true;
    }
    if (!MoveFileExW(p.src.c_str(), p.path.c_str(), MOVEFILE_WRITE_THROUGH)) {
      swapError = GetLastError();
      break;
    }
    p.placed = true;
  }
  if (done < plan.size()) {
    // Put back everything this attempt touched, newest first, so the folder is
    // exactly what it was before the update was tried.
    for (size_t i = done + 1; i-- > 0;) {
      Plan& p = plan[i];
      if (p.placed) DeleteFileW(p.path.c_str());
      if (p.movedAside) MoveFileExW(p.backup.c_str(), p.path.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    DeleteFileW(pendingPath.c_str());
    RemoveTree(stage);
    err = "the update could not be put in place (" + std::to_string(swapError) + ")";
    return false;
  }
  RemoveTree(stage);
  return true;
}

bool InstallBest(const std::wstring& zipPath, const std::wstring& installDir, const std::string& version,
                 const std::wstring& relaunchArgs, unsigned long appPid, std::string& err) {
  if (Writable(installDir)) return Install(zipPath, installDir, version, relaunchArgs, appPid, err);
  // A per-machine install under Program Files that this process cannot write to:
  // the same swap, run by an elevated copy of the app instead of failing.
  const std::wstring dir = StateDir();
  json req;
  req["zip"] = Narrow(zipPath);
  req["dir"] = Narrow(installDir);
  req["version"] = version;
  req["args"] = Narrow(relaunchArgs);
  req["pid"] = (unsigned long long)appPid;
  const std::wstring request = Join(dir, L"apply.json");
  const std::wstring result = Join(dir, L"apply-result.json");
  DeleteFileW(result.c_str());
  if (!WritePending(request, req)) {
    err = "the update could not ask for the elevated helper";
    return false;
  }
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
  sei.lpVerb = L"runas";
  // SelfPath() returns a std::wstring by value, so taking c_str() from the
  // temporary left lpFile pointing at freed memory by the time ShellExecuteExW
  // read it (cppcheck [danglingTemporaryLifetime]). The string is held here for
  // as long as the call needs it.
  const std::wstring selfPath = SelfPath();
  sei.lpFile = selfPath.c_str();
  sei.lpParameters = L"--apply-update";
  sei.nShow = SW_HIDE;
  if (!ShellExecuteExW(&sei) || !sei.hProcess) {
    DeleteFileW(request.c_str());
    err = "the elevated helper could not be started (" + std::to_string(GetLastError()) + ")";
    return false;
  }
  WaitForSingleObject(sei.hProcess, 180000);
  DWORD code = 1;
  GetExitCodeProcess(sei.hProcess, &code);
  CloseHandle(sei.hProcess);
  std::string text;
  if (ReadText(result, text)) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_object()) {
      if (j.value("ok", false)) return true;
      err = j.value("error", std::string("the elevated helper failed"));
      return false;
    }
  }
  err = "the elevated helper exited with " + std::to_string(code);
  return false;
}

void FinishAfterLoad(const std::wstring& installDir) {
  const std::wstring pendingPath = Join(StateDir(), L"pending.json");
  std::string text;
  if (!ReadText(pendingPath, text)) return;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) {
    DeleteFileW(pendingPath.c_str());
    return;
  }
  // Only the build the update was for may call it done. An older build that
  // starts while a pending update exists belongs to the guard, not to itself.
  if (j.value("version", std::string()) != FLOWLOCK_VERSION) return;
  DeleteFileW(pendingPath.c_str());
  json ok;
  ok["version"] = FLOWLOCK_VERSION;
  ok["at"] = Now();
  WriteText(Join(StateDir(), L"update-ok.json"), ok.dump(2));
  // The guard still holds the previous exe for a moment; the sweep retries.
  SweepLater(installDir);
}

bool Restore(const std::wstring& pendingJson, std::string& err) {
  std::string text;
  if (!ReadText(pendingJson, text)) {
    err = "there is no record of what to put back";
    return false;
  }
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object() || !j.contains("files") || !j["files"].is_array()) {
    err = "the record of what to put back cannot be read";
    return false;
  }
  bool ok = true;
  for (const auto& f : j["files"]) {
    if (!f.is_object()) continue;
    const std::wstring path = Widen(f.value("path", std::string()));
    const std::wstring backup = Widen(f.value("backup", std::string()));
    if (path.empty() || backup.empty()) continue;
    if (!Exists(backup)) continue;
    if (Exists(path)) {
      // The file that is in the way may be the image of a process that is still
      // running, so it is moved aside rather than deleted.
      bool moved = false;
      for (int i = 0; i < 3 && !moved; i++) {
        if (i) Sleep(120);
        moved = MoveFileExW(path.c_str(), (path + kBadSuffix).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
      }
      if (!moved) DeleteFileW(path.c_str());
    }
    // An antivirus scanner holding the new file open for a moment is the ordinary
    // case on Windows, and one refused move must not be the difference between a
    // working install and a broken one. Three tries, 120 ms apart.
    bool back = false;
    for (int i = 0; i < 3 && !back; i++) {
      if (i) Sleep(120);
      back = MoveFileExW(backup.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    }
    if (!back) {
      ok = false;
      if (err.empty()) err = "cannot put " + Narrow(path) + " back (" + std::to_string(GetLastError()) + ")";
    }
  }
  return ok;
}

int RunGuard(const std::wstring& version) {
  const std::wstring pendingPath = Join(StateDir(), L"pending.json");
  std::string text;
  if (!ReadText(pendingPath, text)) return 0;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object() || j.value("version", std::string()) != Narrow(version)) return 0;
  const std::wstring dir = Widen(j.value("dir", std::string()));
  const std::wstring args = Widen(j.value("args", std::string()));
  const unsigned long pid = (unsigned long)j.value("pid", (unsigned long long)0);
  const bool test = TestMode();
  if (pid) {
    // The app that asked for this has to be gone before its own build is
    // started again: one instance is the rule it lives by. If it never exits,
    // nothing is started and nothing is undone; the record is left for the next
    // start, which will find the new files already in place.
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (h) {
      const bool gone = WaitForSingleObject(h, 180000) == WAIT_OBJECT_0;
      CloseHandle(h);
      if (!gone) return 0;
    }
  }
  PROCESS_INFORMATION child{};
  bool started = false;
  if (!test) started = Start(Join(dir, L"FlowLock.exe"), args, dir, child);
  int secs = test ? 3 : 60;
  {
    wchar_t buf[16] = L"";
    const DWORD n = GetEnvironmentVariableW(L"FLOWLOCK_UPDATE_GUARD_SECS", buf, 16);
    if (n > 0) {
      const int v = _wtoi(buf);
      if (v > 0 && v < 900) secs = v;
    }
  }
  bool landed = false;
  bool childGone = false;
  for (int i = 0; i < secs * 4 && !landed; i++) {
    Sleep(250);
    if (!Exists(pendingPath)) {
      landed = true;
      break;
    }
    if (started && child.hProcess) {
      DWORD code = STILL_ACTIVE;
      if (GetExitCodeProcess(child.hProcess, &code) && code != STILL_ACTIVE) {
        childGone = true;
        break;
      }
    }
  }
  if (landed) {
    if (started && child.hProcess) CloseHandle(child.hProcess);
    Sweep(dir, 40, 250);
    return 0;
  }
  // The new build never came up. Put the previous files back, say so, and start
  // the build the user already had.
  if (started && child.hProcess) {
    if (!childGone) TerminateProcess(child.hProcess, 1);
    CloseHandle(child.hProcess);
  }
  std::string err;
  const bool restored = Restore(pendingPath, err);
  json failed;
  failed["version"] = Narrow(version);
  failed["error"] = restored ? std::string("the new build did not start") : err;
  failed["restored"] = restored;
  failed["at"] = Now();
  WriteText(Join(StateDir(), L"update-failed.json"), failed.dump(2));
  DeleteFileW(pendingPath.c_str());
  Sweep(dir, 4, 250);
  if (!test) {
    PROCESS_INFORMATION again{};
    if (Start(Join(dir, L"FlowLock.exe"), args, dir, again) && again.hProcess) CloseHandle(again.hProcess);
  }
  return 2;
}

int RunApply() {
  const std::wstring dir = StateDir();
  std::string text;
  if (!ReadText(Join(dir, L"apply.json"), text)) return 1;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return 1;
  std::string err;
  const bool ok = Install(Widen(j.value("zip", std::string())), Widen(j.value("dir", std::string())),
                          j.value("version", std::string()), Widen(j.value("args", std::string())),
                          (unsigned long)j.value("pid", (unsigned long long)0), err);
  json res;
  res["ok"] = ok;
  res["error"] = ok ? std::string() : err;
  WriteText(Join(dir, L"apply-result.json"), res.dump(2));
  DeleteFileW(Join(dir, L"apply.json").c_str());
  return ok ? 0 : 1;
}

}  // namespace appupdate
