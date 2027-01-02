#include "service.h"

#include <windows.h>
#include <psapi.h>
#include <sddl.h>
#pragma comment(lib, "psapi.lib")

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>

#include "config.h"
#include "core/engine.h"
#include "core/matchping.h"
#include "core/sensors.h"
#include "core/ipc.h"
#include "core/stats.h"

using nlohmann::json;

namespace svc {
namespace {

constexpr wchar_t kName[] = L"FlowLockSvc";
constexpr wchar_t kDisplay[] = L"FlowLock Service";
constexpr wchar_t kAbout[] = L"Keeps FlowLock's limits, priorities and quotas enforced after the window closes.";

SERVICE_STATUS_HANDLE g_handle = nullptr;
SERVICE_STATUS g_status{};
HANDLE g_stop = nullptr;
std::atomic<bool> g_running{false};
Engine* g_engine = nullptr;

void Report(DWORD state, DWORD code = NO_ERROR, DWORD waitHint = 0) {
  g_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
  g_status.dwCurrentState = state;
  g_status.dwWin32ExitCode = code;
  g_status.dwWaitHint = waitHint;
  g_status.dwControlsAccepted =
      (state == SERVICE_RUNNING) ? (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_POWEREVENT) : 0;
  if (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING)
    g_status.dwCheckPoint++;
  else
    g_status.dwCheckPoint = 0;
  if (g_handle) SetServiceStatus(g_handle, &g_status);
}

DWORD WINAPI Handler(DWORD control, DWORD, void*, void*) {
  switch (control) {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
      // Ask the engine to stop before telling the manager anything: the stop
      // order is what keeps the machine online, and it happens inside Run().
      Report(SERVICE_STOP_PENDING, NO_ERROR, 5000);
      if (g_stop) SetEvent(g_stop);
      return NO_ERROR;
    case SERVICE_CONTROL_POWEREVENT:
      // Waking from sleep jumps the clock; the engine clamps its own deltas,
      // and the packet threads are still alive, so there is nothing to rebuild.
      return NO_ERROR;
    case SERVICE_CONTROL_INTERROGATE:
      Report(g_status.dwCurrentState);
      return NO_ERROR;
    default:
      return ERROR_CALL_NOT_IMPLEMENTED;
  }
}

json StatusJson(Engine& eng, Config& cfg) {
  json j;
  j["downBps"] = eng.totalDownBps();
  j["upBps"] = eng.totalUpBps();
  j["gameMode"] = eng.engaged();
  j["engagedGame"] = eng.engagedGame();
  {
    // What the in-game overlay draws. Published here because the overlay has to
    // survive the window being unloaded in tray mode.
    sensors::Snapshot sn = eng.sensorsSnapshot();
    j["fps"] = sn.fps;
    j["cpuPct"] = sn.cpuPct;
    j["ramUsedMb"] = sn.ramUsedMb;
    j["gpuPct"] = sn.gpuPct;
    j["cpuTempC"] = sn.cpuTempC;
  }
  j["autoEngaged"] = eng.autoEngaged();
  j["panic"] = eng.panic();
  j["lineDownKBs"] = (long long)(eng.lineDownBps() / 1024.0);
  j["lineUpKBs"] = (long long)(eng.lineUpBps() / 1024.0);
  {
    const LineTestInfo lt = eng.lineTest();
    j["ltPhase"] = lt.phase;
    j["ltDownBps"] = lt.downBps;
    j["ltUpBps"] = lt.upBps;
    j["ltAt"] = lt.atUnix;
    j["ltFail"] = lt.failCode;
  }
  j["connTracked"] = (long long)eng.connTracked();
  // Phase 2 measurement: what the engine holds and what the service itself
  // costs. Counts only; nothing here changes what the engine does.
  {
    const Engine::MemStats ms = eng.memStats();
    j["memProcs"] = (long long)ms.procs;
    j["memFlows"] = (long long)ms.flows;
    j["memFallback"] = (long long)ms.fallback;
    j["memPending"] = (long long)ms.pending;
    j["memConnBuckets"] = (long long)ms.connBuckets;
    j["memPingSamples"] = (long long)ms.pingSamples;
    j["memRemoteSlots"] = (long long)ms.remoteSlots;
    j["memActiveSends"] = ms.activeSends;
    j["memIntercept"] = ms.intercept;
    j["memSniff"] = ms.sniff;
    j["memQueueTimeMs"] = ms.queueTimeMs;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
      j["memPrivateKB"] = (long long)(pmc.PrivateUsage / 1024);
      j["memWorkingSetKB"] = (long long)(pmc.WorkingSetSize / 1024);
      j["memPeakWorkingSetKB"] = (long long)(pmc.PeakWorkingSetSize / 1024);
    }
    HANDLE h = GetCurrentProcess();
    DWORD handles = 0;
    if (GetProcessHandleCount(h, &handles)) j["memHandles"] = (long long)handles;
  }
  // Everything the window draws, so one poll answers every gauge on screen and
  // the window never has to guess what the service is doing.
  j["prioClamping"] = eng.prioClamping();
  j["pingMs"] = eng.pingMs();
  // The strip's ping: which server the game is on, and the wire to it. The window
  // draws this, the service is where the packets are seen.
  j["matchRtt"] = matchping::Rtt();
  j["matchState"] = matchping::State();
  j["matchPps"] = matchping::EndpointPps();
  {
    const uint32_t ip = matchping::Endpoint();
    char b[32];
    snprintf(b, sizeof b, "%u.%u.%u.%u", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
    j["matchIp"] = ip ? std::string(b) : std::string();
  }
  j["pingNormalMs"] = eng.pingBaseline();
  j["pingLossPct"] = eng.pingLossPct();
  j["pingJitterMs"] = eng.pingJitterMs();
  j["pingGuardState"] = eng.pingState();
  j["pingGuardActive"] = eng.pingGuardActive();
  j["pingTargetServer"] = eng.pingOnServer();  // true while the guard measures the game's server
  j["pingHistory"] = eng.pingHistory();
  j["detectedGame"] = eng.detectedGame();
  j["detectedForeground"] = eng.detectedForeground();
  j["gamePid"] = (int)eng.gamePid();
  j["launcher"] = eng.launcherRunning();
  j["interceptOn"] = eng.interceptOn();
  j["sniffOn"] = eng.sniffOn();
  j["blockedApps"] = eng.blockedApps();
  j["throttledApps"] = eng.throttledApps();
  j["blockedNames"] = eng.blockedNames();
  j["lightMode"] = eng.light();
  j["lightBlocked"] = eng.lightBlocked();
  j["lightThrottled"] = eng.lightThrottled();
  j["lightError"] = eng.lightError();
  j["lightWant"] = eng.lightWantList();
  j["running"] = eng.running();
  j["pid"] = (int)GetCurrentProcessId();
  json apps = json::array();
  for (const auto& r : eng.snapshot()) {
    if (r.downBps + r.upBps < 1024.0 && !r.throttled) continue;
    apps.push_back({{"name", r.name},
                    {"downBps", r.downBps},
                    {"upBps", r.upBps},
                    {"level", r.level},
                    {"throttled", r.throttled}});
  }
  j["apps"] = apps;
  json qs = json::array();
  for (const auto& q : eng.quotaStatus())
    qs.push_back({{"id", q.id},
                  {"app", q.app},
                  {"usedMB", q.used / (1024ull * 1024ull)},
                  {"limitMB", q.limit / (1024ull * 1024ull)},
                  // Exact bytes as well: a bar drawn from whole megabytes sits
                  // at zero for the first megabyte of a 5 MB quota.
                  {"usedBytes", q.used},
                  {"limitBytes", q.limit},
                  {"reached", q.reached},
                  {"action", q.action}});
  j["quotas"] = qs;
  return j;
}

// Write a file whole or not at all: a half written config on a power cut is a
// config the next start cannot read.
bool WriteAtomically(const std::filesystem::path& path, const std::string& text, std::string& err) {
  auto tmp = path;
  tmp += L".tmp";
  {
    std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
    if (!f) {
      err = "cannot write " + tmp.string();
      return false;
    }
    f << text;
    f.flush();
    if (!f) {
      err = "cannot finish writing " + tmp.string();
      return false;
    }
  }
  // The bytes must be on the disk before the name changes, or a power cut can
  // leave a renamed file with nothing in it.
  {
    HANDLE hf = CreateFileW(tmp.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf != INVALID_HANDLE_VALUE) {
      FlushFileBuffers(hf);
      CloseHandle(hf);
    }
  }
  // One call, with the write flushed through: the original file is replaced,
  // never deleted first, so a power cut at any point leaves the old settings or
  // the new ones and never nothing.
  if (!MoveFileExW(tmp.wstring().c_str(), path.wstring().c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    err = "cannot replace " + path.string();
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    return false;
  }
  return true;
}

// The window runs elevated (the manifest asks for administrator), so a command
// that changes something must come from an administrator or from SYSTEM. A plain
// user on the same machine may read status and history and nothing else.
// The window lives in the session the user is looking at. A command from another
// session on a shared machine is not the window, even when it only reads.
bool ClientInActiveSession(HANDLE pipe) {
  ULONG pid = 0;
  DWORD sid = 0;
  if (!GetNamedPipeClientProcessId(pipe, &pid)) return false;
  if (!ProcessIdToSessionId(pid, &sid)) return false;
  const DWORD active = WTSGetActiveConsoleSessionId();
  if (active == 0xFFFFFFFF) return true;  // no console session: nothing to compare
  return sid == active;
}

bool ClientIsAdmin(HANDLE pipe) {
  ULONG pid = 0;
  if (!GetNamedPipeClientProcessId(pipe, &pid)) return false;
  HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!proc) return false;
  bool admin = false;
  HANDLE tok = nullptr;
  if (OpenProcessToken(proc, TOKEN_QUERY, &tok)) {
    BYTE buf[SECURITY_MAX_SID_SIZE];
    DWORD n = sizeof(buf);
    PSID admins = nullptr;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                 &admins)) {
      BOOL member = FALSE;
      if (CheckTokenMembership(tok, admins, &member)) admin = member != FALSE;
      FreeSid(admins);
    }
    CloseHandle(tok);
  }
  CloseHandle(proc);
  return admin;
}

std::string Handle(Engine& eng, Config& cfg, const std::string& body, bool& ok, bool admin, bool ownSession) {
  json req = json::parse(body, nullptr, false);
  ok = false;
  if (req.is_discarded() || !req.is_object() || !req.contains("cmd")) {
    return json{{"ok", false}, {"error", "request is not JSON with a cmd"}}.dump();
  }
  json out;
  out["id"] = req.value("id", (unsigned long long)0);
  const std::string c = req.value("cmd", std::string());
  const json args = req.value("args", json::object());

  // Anything that changes the machine asks for an administrator. Reading status,
  // history and connections stays open to the signed-in user who owns the window.
  static const char* kAdminOnly[] = {ipc::cmd::kSetConfig, ipc::cmd::kPanic,        ipc::cmd::kGameEngage,
                                     ipc::cmd::kGameDisengage, ipc::cmd::kQuotaTopUp, ipc::cmd::kQuotaReset,
                                     ipc::cmd::kExport, ipc::cmd::kLineMeasure, ipc::cmd::kEvents};
  if (!admin) {
    for (const char* a : kAdminOnly) {
      if (c == a) {
        out["ok"] = false;
        out["error"] = "this command needs an administrator";
        return out.dump();
      }
    }
  }
  // Events are taken out of the queue when they are read, so a read from another
  // session would quietly steal the window's quota alerts. The same reason puts
  // the command behind the administrator list above: a plain user's process in
  // this session could empty the queue the window shows. The window itself runs
  // elevated (the manifest asks for it), so it is unaffected.
  if (!ownSession && (c == ipc::cmd::kEvents || c == ipc::cmd::kSnapshot)) {
    out["ok"] = false;
    out["error"] = "this command belongs to the session in front of the user";
    return out.dump();
  }

  if (c == ipc::cmd::kStatus) {
    out["status"] = StatusJson(eng, cfg);
  } else if (c == ipc::cmd::kSnapshot) {
    json apps = json::array();
    for (const auto& r : eng.snapshot())
      apps.push_back({{"name", r.name},
                      {"path", r.path},
                      {"instances", r.instances},
                      {"downBps", r.downBps},
                      {"upBps", r.upBps},
                      {"level", r.level},
                      {"throttled", r.throttled},
                      {"blocked", r.blocked}});
    out["apps"] = apps;
  } else if (c == ipc::cmd::kPanic) {
    eng.setPanic(args.value("on", false));
    out["panic"] = eng.panic();
  } else if (c == ipc::cmd::kGameEngage) {
    const std::string game = args.value("game", std::string());
    if (game.empty()) {
      return json{{"ok", false}, {"error", "game.engage needs a game"}}.dump();
    }
    // An automatic engagement (the detector, not a press) only slows other apps.
    eng.engage(game, args.value("auto", false));
    out["engagedGame"] = eng.engagedGame();
    out["autoEngaged"] = eng.autoEngaged();
  } else if (c == ipc::cmd::kGameDisengage) {
    eng.disengage();
  } else if (c == ipc::cmd::kQuotaTopUp) {
    const std::string id = args.value("id", std::string());
    const long long mb = args.value("mb", (long long)0);
    bool found = false;
    {
      std::lock_guard<std::mutex> lk(cfg.m);
      for (auto& q : cfg.quotas) {
        if (q.id != id) continue;
        if (mb > 0) q.extraBytes += (uint64_t)mb * 1024ull * 1024ull;
        found = true;
      }
    }
    if (!found) return json{{"ok", false}, {"error", "no quota with that id"}}.dump();
    cfg.save();
    out["quotas"] = json::array();
    for (const auto& q : eng.quotaStatus())
      out["quotas"].push_back({{"id", q.id}, {"usedMB", q.used / (1024ull * 1024ull)}});
  } else if (c == ipc::cmd::kEvents) {
    // Quota warnings belong to whoever shows them. The service hands them over
    // and forgets them, so a window that was closed during the crossing still
    // gets told the moment it opens.
    json evs = json::array();
    for (const auto& e : eng.takeQuotaEvents())
      evs.push_back({{"id", e.id},
                     {"app", e.app},
                     {"warn", e.kind == quota::EventKind::Warn},
                     {"pct", e.pct},
                     {"usedMB", e.used / (1024ull * 1024ull)},
                     {"limitMB", e.limit / (1024ull * 1024ull)},
                     {"action", e.action}});
    out["events"] = evs;
  } else if (c == ipc::cmd::kLineMeasure) {
    out["started"] = eng.measureLineNow();
  } else if (c == ipc::cmd::kQuotaReset) {
    eng.resetQuota(args.value("id", std::string()));
  } else if (c == ipc::cmd::kHistory) {
    const std::string app = args.value("app", std::string());
    json days = json::array();
    for (const auto& d : eng.appHistory(app))
      days.push_back({{"day", d.day}, {"date", stats::DayText(d.day)}, {"down", d.down}, {"up", d.up}});
    out["app"] = app;
    out["days"] = days;
    out["apps"] = eng.historyApps();
  } else if (c == ipc::cmd::kConnections) {
    const size_t max = (size_t)args.value("max", (long long)200);
    json rows = json::array();
    for (const auto& e : eng.recentConnections(max))
      rows.push_back({{"ts", e.ts},
                      {"app", e.app},
                      {"remote", e.remote},
                      {"remotePort", e.remotePort},
                      {"proto", (int)e.proto},
                      {"verdict", stats::VerdictName(e.verdict)},
                      {"rule", e.rule}});
    out["connections"] = rows;
  } else if (c == ipc::cmd::kExport) {
    const std::string dir = args.value("dir", std::string());
    if (dir.empty()) return json{{"ok", false}, {"error", "export needs a dir"}}.dump();
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(dir), ec);
    std::string err;
    if (!WriteAtomically(std::filesystem::path(dir) / L"flowlock-history.csv", eng.exportHistoryCsv(), err))
      return json{{"ok", false}, {"error", err}}.dump();
    json rows;
    std::string conn = "time,app,remote,remote_port,protocol,verdict,rule\n";
    for (const auto& e : eng.recentConnections(20000))
      conn += std::to_string(e.ts) + "," + stats::CsvCell(e.app) + "," + stats::CsvCell(e.remote) + "," +
              std::to_string(e.remotePort) + "," + (e.proto == 6 ? "tcp" : e.proto == 17 ? "udp" : "other") +
              "," + stats::VerdictName(e.verdict) + "," + stats::CsvCell(e.rule) + "\n";
    if (!WriteAtomically(std::filesystem::path(dir) / L"flowlock-connections.csv", conn, err))
      return json{{"ok", false}, {"error", err}}.dump();
    out["dir"] = dir;
  } else if (c == ipc::cmd::kGetConfig) {
    // The live config, written out if it has never been written: a service on a
    // fresh machine has defaults in memory and no file yet, and answering "{}"
    // would tell the window the app has no settings at all.
    auto path = FlowLockDataDir() / L"config.json";
    if (!std::filesystem::exists(path)) cfg.save();
    std::ifstream f(path);
    std::string text = f ? std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>())
                         : std::string();
    if (text.empty()) {
      cfg.save();
      std::ifstream f2(path);
      text = f2 ? std::string((std::istreambuf_iterator<char>(f2)), std::istreambuf_iterator<char>())
                : std::string("{}");
    }
    out["config"] = text;
  } else if (c == ipc::cmd::kSetConfig) {
    const std::string text = args.value("config", std::string());
    json parsed = json::parse(text, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object())
      return json{{"ok", false}, {"error", "config is not a JSON object"}}.dump();
    std::string err;
    if (!WriteAtomically(FlowLockDataDir() / L"config.json", text, err))
      return json{{"ok", false}, {"error", err}}.dump();
    // The engine re-reads the config every tick, so loading it here is all a
    // change needs: no live structure is mutated from this thread. The load has
    // to be checked: telling the window a change took while the service kept the
    // old state is the one answer that cannot be recovered from.
    if (!cfg.load()) {
      out["reloaded"] = false;
      out["ok"] = false;
      ok = false;
      out["error"] = "the config was written but could not be reloaded";
      return out.dump();
    }
    out["reloaded"] = true;
  } else {
    return json{{"ok", false}, {"error", "unknown command: " + c}}.dump();
  }
  out["ok"] = true;
  ok = true;
  return out.dump();
}

HANDLE CreateServerPipe() {
  PSECURITY_DESCRIPTOR sd = nullptr;
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  // The service and administrators may do anything; the user sitting at the
  // machine may read and write (that is the window), and nobody else may touch
  // the pipe. AU was every authenticated account - other local accounts, and
  // anything that logged on over the network - so it is IU, interactive users,
  // which is exactly the window and nothing else.
  if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)",
                                                           SDDL_REVISION_1, &sd, nullptr)) {
    sa.lpSecurityDescriptor = sd;
  }
  // FILE_FLAG_FIRST_PIPE_INSTANCE: if something else already owns this name the
  // create fails instead of quietly sharing it, so the window can never be
  // answered by a process that got there first.
  HANDLE h = CreateNamedPipeW(ipc::kPipeName,
                              PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                              PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0,
                              sa.lpSecurityDescriptor ? &sa : nullptr);
  if (sd) LocalFree(sd);
  return h;
}

// Wait for an overlapped operation to finish, but give up the wait every so
// often so a stop request is never stuck behind a client that went quiet.
bool WaitOverlapped(HANDLE pipe, OVERLAPPED& ov, DWORD& got, bool& stopped, ULONGLONG deadline = 0) {
  stopped = false;
  for (;;) {
    DWORD w = WaitForSingleObject(ov.hEvent, 200);
    if (w == WAIT_OBJECT_0) break;
    if (w != WAIT_TIMEOUT) return false;
    if (!g_running) {
      CancelIo(pipe);
      stopped = true;
      return false;
    }
    // A deadline of 0 means wait as long as the service runs (the accept loop
    // is allowed to sit for hours). Inside a client connection it is set: one
    // local process must not be able to own the only client slot by connecting
    // and then going quiet, or by never reading the reply.
    if (deadline && GetTickCount64() >= deadline) {
      CancelIo(pipe);
      return false;
    }
  }
  return GetOverlappedResult(pipe, &ov, &got, FALSE) != 0;
}

void ServeClient(HANDLE pipe, Engine& eng, Config& cfg) {
  ipc::Parser parser;
  const bool admin = ClientIsAdmin(pipe);
  const bool ownSession = ClientInActiveSession(pipe);
  // There is exactly one client slot. A local process that connects and then
  // sends nothing (or stops reading) would hold it for the life of the service,
  // and the window would look like the service had gone. Two clocks do that: a
  // client that has not asked for anything yet is dropped after eight seconds,
  // which is what a process squatting on the slot costs the window, and a
  // conversation that has already been served gets the full thirty.
  ULONGLONG deadline = GetTickCount64() + 8000;
  const ULONGLONG talkDeadline = GetTickCount64() + 30000;
  bool served = false;
  char buf[16384];
  for (;;) {
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return;
    DWORD got = 0;
    bool stopped = false;
    BOOL started = ReadFile(pipe, buf, sizeof(buf), nullptr, &ov);
    bool okRead = false;
    if (started) {
      okRead = GetOverlappedResult(pipe, &ov, &got, TRUE) != 0;
    } else if (GetLastError() == ERROR_IO_PENDING) {
      okRead = WaitOverlapped(pipe, ov, got, stopped, deadline);
    }
    CloseHandle(ov.hEvent);
    if (stopped || !okRead || got == 0) return;
    parser.feed(buf, got);
    ipc::Type type{};
    std::string body;
    while (parser.next(type, body)) {
      if (type != ipc::Type::Request) continue;
      served = true;
      bool ok = false;
      std::string reply = Handle(eng, cfg, body, ok, admin, ownSession);
      std::string frame = ipc::Encode(ipc::Type::Reply, reply);
      if (frame.empty())
        frame = ipc::Encode(ipc::Type::Reply,
                            json{{"ok", false}, {"error", "the answer is larger than one frame"}}.dump());
      if (frame.empty()) return;
      // The pipe is overlapped, so the write needs an OVERLAPPED too: a plain
      // WriteFile here can report completion before the bytes have gone.
      OVERLAPPED wov{};
      wov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (!wov.hEvent) return;
      DWORD written = 0;
      BOOL started = WriteFile(pipe, frame.data(), (DWORD)frame.size(), nullptr, &wov);
      bool okWrite = false;
      if (started) {
        okWrite = GetOverlappedResult(pipe, &wov, &written, TRUE) != 0;
      } else if (GetLastError() == ERROR_IO_PENDING) {
        bool stopped = false;
        okWrite = WaitOverlapped(pipe, wov, written, stopped, deadline);
        if (stopped) okWrite = false;
      }
      CloseHandle(wov.hEvent);
      if (!okWrite || written != (DWORD)frame.size()) return;
    }
    if (served) deadline = talkDeadline;
    if (parser.bad()) return;
  }
}

void PipeLoop(Engine* eng, Config* cfg) {
  while (g_running) {
    HANDLE pipe = CreateServerPipe();
    if (pipe == INVALID_HANDLE_VALUE) {
      // Access denied means another process is holding the pipe name: that is a
      // security event, not a transient failure, so it is recorded and the retry
      // slows right down instead of spinning.
      if (GetLastError() == ERROR_ACCESS_DENIED) {
        HANDLE ev = RegisterEventSourceW(nullptr, L"FlowLock");
        if (ev) {
          LPCWSTR msg[] = {L"Another process already owns the FlowLock pipe. Commands are refused until it is gone."};
          ReportEventW(ev, EVENTLOG_WARNING_TYPE, 0, 1, nullptr, 1, 0, msg, nullptr);
          DeregisterEventSource(ev);
        }
        Sleep(5000);
      } else {
        Sleep(500);
      }
      continue;
    }
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) {
      CloseHandle(pipe);
      return;
    }
    BOOL connected = ConnectNamedPipe(pipe, &ov);
    DWORD got = 0;
    bool stopped = false;
    if (!connected && GetLastError() == ERROR_IO_PENDING) {
      connected = WaitOverlapped(pipe, ov, got, stopped);
    } else if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) {
      connected = TRUE;
    }
    CloseHandle(ov.hEvent);
    if (!g_running || stopped) {
      CloseHandle(pipe);
      break;
    }
    if (connected) ServeClient(pipe, *eng, *cfg);
    FlushFileBuffers(pipe);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
  }
}

void WINAPI ServiceMain(DWORD, wchar_t**) {
  g_handle = RegisterServiceCtrlHandlerExW(kName, Handler, nullptr);
  if (!g_handle) return;
  Report(SERVICE_START_PENDING, NO_ERROR, 10000);

  g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!g_stop) {
    Report(SERVICE_STOPPED, GetLastError());
    return;
  }

  // The service's files live where the service can find them again: under
  // ProgramData, not under the profile of whoever happens to be logged in.
  UseMachineStorage(true);

  static Config cfg;
  cfg.load();
  // Write the defaults out on a first run, so the window and every later start
  // read the same file the engine is actually using.
  if (!std::filesystem::exists(FlowLockDataDir() / L"config.json")) cfg.save();
  static Engine engine(cfg);
  std::string err;
  // Order: config, then the pipe, then the driver handle. A window that
  // connects before the engine is up gets a clear error, not a hang.
  if (!engine.start(err)) {
    // No driver means no enforcement. Say so and stop, rather than run and
    // pretend: the window reports the service is not running.
    Report(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
    return;
  }
  g_engine = &engine;
  g_running = true;
  std::thread pipes(PipeLoop, &engine, &cfg);
  Report(SERVICE_RUNNING);

  WaitForSingleObject(g_stop, INFINITE);

  g_running = false;
  Report(SERVICE_STOP_PENDING, NO_ERROR, 10000);
  // Stop order matters more than start order: the engine shuts its handles
  // down first so the machine's traffic flows natively again, and only then
  // are the threads joined.
  engine.stop();
  if (pipes.joinable()) pipes.join();
  g_engine = nullptr;
  CloseHandle(g_stop);
  g_stop = nullptr;
  Report(SERVICE_STOPPED);
}

}  // namespace

int Run() {
  SERVICE_TABLE_ENTRYW table[] = {{(LPWSTR)kName, ServiceMain}, {nullptr, nullptr}};
  if (!StartServiceCtrlDispatcherW(table)) {
    // Not started by the manager: that is not an error worth a dialog, but the
    // caller should know it did nothing.
    return 2;
  }
  return 0;
}

bool Start(std::string& err) {
  if (g_engineStartTrace) g_engineStartTrace("svc: Start entered");
  if (ServiceRunning()) return true;
  SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
  if (!scm) {
    err = "cannot open the service manager (administrator rights are needed)";
    return false;
  }
  SC_HANDLE svc = OpenServiceW(scm, kName, SERVICE_START | SERVICE_QUERY_STATUS);
  if (!svc) {
    const DWORD e = GetLastError();
    CloseServiceHandle(scm);
    err = e == ERROR_SERVICE_DOES_NOT_EXIST ? "the service is not installed on this machine"
                                            : "cannot open the service (error " + std::to_string(e) + ")";
    return false;
  }
  // A start the manager already has in hand is not a failure: the state is
  // waited for below either way, so the answer is the service's, not ours.
  if (!StartServiceW(svc, 0, nullptr)) {
    const DWORD e = GetLastError();
    // Already running is not a refusal; anything else is, and the caller is told
    // exactly what the manager said.
    if (e != ERROR_SERVICE_ALREADY_RUNNING) {
      CloseServiceHandle(svc);
      CloseServiceHandle(scm);
      err = "the service manager refused the start (error " + std::to_string(e) + ")";
      return false;
    }
  }
  bool running = false;
  for (int i = 0; i < 60 && !running; ++i) {
    SERVICE_STATUS st{};
    if (QueryServiceStatus(svc, &st)) running = st.dwCurrentState == SERVICE_RUNNING;
    if (!running) Sleep(100);
  }
  CloseServiceHandle(svc);
  CloseServiceHandle(scm);
  if (!running) err = "the service did not reach running";
  return running;
}

bool Install(std::wstring& err) {
  wchar_t path[MAX_PATH]{};
  if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {
    err = L"cannot find the exe path";
    return false;
  }
  SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE);
  if (!scm) {
    err = L"cannot open the service manager (administrator rights are needed)";
    return false;
  }
  std::wstring cmd = L"\"" + std::wstring(path) + L"\" --service";
  SC_HANDLE svc = CreateServiceW(scm, kName, kDisplay, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                 SERVICE_AUTO_START, SERVICE_ERROR_NORMAL, cmd.c_str(), nullptr, nullptr,
                                 nullptr, L"LocalSystem", nullptr);
  if (!svc) {
    DWORD e = GetLastError();
    CloseServiceHandle(scm);
    if (e == ERROR_SERVICE_EXISTS) {
      err = L"the service is already installed";
    } else {
      err = L"cannot create the service (error " + std::to_wstring(e) + L")";
    }
    return false;
  }
  // If it dies, the manager brings it back: enforcement is the point.
  SC_ACTION actions[3] = {{SC_ACTION_RESTART, 1000}, {SC_ACTION_RESTART, 2000}, {SC_ACTION_NONE, 0}};
  SERVICE_FAILURE_ACTIONSW fa{};
  fa.dwResetPeriod = 60;
  fa.cActions = 3;
  fa.lpsaActions = actions;
  ChangeServiceConfig2W(svc, SERVICE_CONFIG_FAILURE_ACTIONS, &fa);
  SERVICE_DESCRIPTIONW desc{};
  desc.lpDescription = (LPWSTR)kAbout;
  ChangeServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, &desc);
  CloseServiceHandle(svc);
  CloseServiceHandle(scm);
  return true;
}

// A squatter can own the pipe name before the service does, so the window checks
// who is on the other end before it sends a single setting. 1 = LocalSystem (the
// service), 0 = somebody else, -1 = cannot tell (then it carries on: refusing to
// talk to our own service would be worse than the risk it guards against).
int ServerOwner(HANDLE pipe) {
  ULONG pid = 0;
  if (!GetNamedPipeServerProcessId(pipe, &pid)) return -1;
  HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!proc) return -1;
  int owner = -1;
  HANDLE tok = nullptr;
  if (OpenProcessToken(proc, TOKEN_QUERY, &tok)) {
    BYTE buf[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD n = 0;
    if (GetTokenInformation(tok, TokenUser, buf, sizeof(buf), &n)) {
      BYTE sid[SECURITY_MAX_SID_SIZE];
      DWORD sn = sizeof(sid);
      if (CreateWellKnownSid(WinLocalSystemSid, nullptr, sid, &sn))
        owner = EqualSid(((TOKEN_USER*)buf)->User.Sid, (PSID)sid) ? 1 : 0;
    }
    CloseHandle(tok);
  }
  CloseHandle(proc);
  return owner;
}

bool Call(const std::string& request, std::string& reply, std::wstring& err) {
  HANDLE h = INVALID_HANDLE_VALUE;
  DWORD last = 0;
  // The clock starts before the connect: waiting for the pipe is part of the
  // wait the window can afford, not something that happens outside it.
  const ULONGLONG deadline = GetTickCount64() + 3000;
  for (int attempt = 0; attempt < 40; attempt++) {
    if (GetTickCount64() >= deadline) break;
    h = CreateFileW(ipc::kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                    FILE_FLAG_OVERLAPPED, nullptr);
    if (h != INVALID_HANDLE_VALUE) break;
    last = GetLastError();
    if (last != ERROR_PIPE_BUSY && last != ERROR_FILE_NOT_FOUND && last != ERROR_PIPE_NOT_CONNECTED) {
      err = L"cannot open the pipe (error " + std::to_wstring(last) + L")";
      return false;
    }
    WaitNamedPipeW(ipc::kPipeName, 250);
  }
  if (h == INVALID_HANDLE_VALUE) {
    err = L"the service did not open its pipe (error " + std::to_wstring(last) + L")";
    return false;
  }
  if (ServerOwner(h) == 0) {
    CloseHandle(h);
    err = L"another process is holding the FlowLock pipe";
    return false;
  }
  // Every wait below shares that same deadline: a service that stops answering
  // costs one failed call, never a window killed from Task Manager.
  std::string frame = ipc::Encode(ipc::Type::Request, request);
  if (frame.empty()) {
    CloseHandle(h);
    err = L"the request is larger than one frame";
    return false;
  }
  bool wrote = false;
  {
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD written = 0;
    if (ov.hEvent) {
      if (WriteFile(h, frame.data(), (DWORD)frame.size(), nullptr, &ov)) {
        wrote = GetOverlappedResult(h, &ov, &written, TRUE) != 0;
      } else if (GetLastError() == ERROR_IO_PENDING) {
        wrote = WaitForSingleObject(ov.hEvent, 2000) == WAIT_OBJECT_0 &&
                GetOverlappedResult(h, &ov, &written, FALSE) != 0;
      }
      CloseHandle(ov.hEvent);
    }
  }
  if (!wrote) {
    CloseHandle(h);
    err = L"cannot write to the pipe (error " + std::to_wstring(GetLastError()) + L")";
    return false;
  }
  ipc::Parser parser;
  char buf[65536];
  bool answered = false;
  while (!answered && GetTickCount64() < deadline) {
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) break;
    DWORD got = 0;
    BOOL started = ReadFile(h, buf, sizeof(buf), nullptr, &ov);
    bool okRead = false;
    if (started) {
      okRead = GetOverlappedResult(h, &ov, &got, TRUE) != 0;
    } else if (GetLastError() == ERROR_IO_PENDING) {
      ULONGLONG nowMs = GetTickCount64();
      DWORD wait = (DWORD)(nowMs < deadline ? deadline - nowMs : 1);
      if (wait > 1000) wait = 1000;
      okRead = WaitForSingleObject(ov.hEvent, wait) == WAIT_OBJECT_0 &&
               GetOverlappedResult(h, &ov, &got, FALSE) != 0;
    }
    if (!okRead) {
      CancelIoEx(h, &ov);
      CloseHandle(ov.hEvent);
      break;
    }
    CloseHandle(ov.hEvent);
    if (got == 0) break;
    parser.feed(buf, got);
    ipc::Type t{};
    std::string body;
    while (parser.next(t, body))
      if (t == ipc::Type::Reply) {
        answered = true;
        reply = body;
      }
  }
  CloseHandle(h);
  if (!answered) {
    err = L"the service did not answer";
    return false;
  }
  return true;
}

bool ServiceRunning() {
  SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
  if (!scm) return false;
  SC_HANDLE svc = OpenServiceW(scm, kName, SERVICE_QUERY_STATUS);
  bool running = false;
  if (svc) {
    SERVICE_STATUS st{};
    if (QueryServiceStatus(svc, &st)) running = st.dwCurrentState == SERVICE_RUNNING;
    CloseServiceHandle(svc);
  }
  CloseServiceHandle(scm);
  return running;
}

bool Uninstall(std::wstring& err) {
  SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
  if (!scm) {
    err = L"cannot open the service manager (administrator rights are needed)";
    return false;
  }
  SC_HANDLE svc = OpenServiceW(scm, kName, SERVICE_STOP | DELETE | SERVICE_QUERY_STATUS);
  if (!svc) {
    CloseServiceHandle(scm);
    err = L"the service is not installed";
    return false;
  }
  SERVICE_STATUS st{};
  ControlService(svc, SERVICE_CONTROL_STOP, &st);
  bool ok = DeleteService(svc) != 0;
  if (!ok) err = L"cannot delete the service (error " + std::to_wstring(GetLastError()) + L")";
  CloseServiceHandle(svc);
  CloseServiceHandle(scm);
  return ok;
}

}  // namespace svc
