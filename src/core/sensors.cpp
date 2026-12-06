#include "core/sensors.h"
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tdh.h>
#include <comdef.h>
#include <wbemidl.h>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "tdh.lib")

namespace sensors {
namespace {

const GUID kDxgiProvider = {0xCA11C036, 0x0102, 0x4A2D, {0xA6, 0xAD, 0xF0, 0x3C, 0xFE, 0xD5, 0xD3, 0xC9}};
const GUID kD3d9Provider = {0x783ACA0A, 0x89D1, 0x4C4C, {0xA7, 0xA4, 0x47, 0x4B, 0x44, 0x2C, 0x4A, 0x2A}};

std::atomic<uint32_t> g_pid{0};
std::atomic<long long> g_frameCount{0};
std::atomic<bool> g_etwRunning{false};

// ---- CPU load: two GetSystemTimes samples --------------------------------
uint64_t FileTimeToU64(const FILETIME& f) {
  return ((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime;
}
double CpuLoad() {
  static uint64_t prevIdle = 0, prevKernel = 0, prevUser = 0;
  FILETIME idle, kernel, user;
  if (!GetSystemTimes(&idle, &kernel, &user)) return -1;
  uint64_t i = FileTimeToU64(idle), k = FileTimeToU64(kernel), u = FileTimeToU64(user);
  if (prevKernel == 0) { prevIdle = i; prevKernel = k; prevUser = u; return -1; }
  uint64_t dIdle = i - prevIdle;
  uint64_t dTotal = (k - prevKernel) + (u - prevUser);
  prevIdle = i; prevKernel = k; prevUser = u;
  if (dTotal == 0) return -1;
  double busy = (double)(dTotal - dIdle) * 100.0 / (double)dTotal;
  if (busy < 0) busy = 0;
  if (busy > 100) busy = 100;
  return busy;
}

// ---- CPU temperature: ACPI thermal zone through WMI ----------------------
// The only temperature source that needs no kernel driver of our own. It is the
// zone the firmware publishes; when a board does not publish one the reading is
// -1 and the overlay shows "--" rather than a made-up number. Bundling a
// hardware-access driver (the Afterburner route) is exactly what anti-cheat
// treats as a threat, so it is not an option here.
double ReadThermalZone() {
  static double cached = -1;
  static ULONGLONG lastTry = 0;
  ULONGLONG now = GetTickCount64();
  if (lastTry && now - lastTry < 3000) return cached;
  lastTry = now;
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  bool didInit = SUCCEEDED(hr);
  if (hr == RPC_E_CHANGED_MODE) didInit = false;
  IWbemLocator* loc = nullptr;
  IWbemServices* svc = nullptr;
  IEnumWbemClassObject* en = nullptr;
  double out = -1;
  if (SUCCEEDED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
                                 (void**)&loc))) {
    BSTR ns = SysAllocString(L"ROOT\\WMI");
    if (SUCCEEDED(loc->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &svc))) {
      CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                        RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
      BSTR lang = SysAllocString(L"WQL");
      BSTR q = SysAllocString(L"SELECT CurrentTemperature FROM MSAcpi_ThermalZoneTemperature");
      if (SUCCEEDED(svc->ExecQuery(lang, q, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en))) {
        IWbemClassObject* obj = nullptr;
        ULONG got = 0;
        while (en && S_OK == en->Next(WBEM_INFINITE, 1, &obj, &got) && got) {
          VARIANT v;
          VariantInit(&v);
          if (SUCCEEDED(obj->Get(L"CurrentTemperature", 0, &v, nullptr, nullptr)) && v.vt == VT_I4) {
            // tenths of a kelvin
            double c = (double)v.lVal / 10.0 - 273.15;
            if (c > -20 && c < 150) { out = c; VariantClear(&v); obj->Release(); break; }
          }
          VariantClear(&v);
          obj->Release();
          obj = nullptr;
        }
      }
      SysFreeString(lang);
      SysFreeString(q);
      SysFreeString(ns);
    }
    if (en) en->Release();
    if (svc) svc->Release();
    loc->Release();
  }
  if (didInit) CoUninitialize();
  cached = out;
  return cached;
}

// Deliberately does not open the game process at all. Reading its memory would need
// a handle with PROCESS_VM_READ on the game, which is the one thing an overlay on a
// protected game should never ask for. The overlay shows whole-machine RAM instead.
double GameWorkingSetMb(uint32_t) { return -1; }

// ---- Frame timing: ETW on the display stack's own provider ---------------
// This is how PresentMon measures frames, and it is read-only: we subscribe to
// events the graphics stack already emits. Nothing is injected into the game and
// nothing hooks the game's Present, which is what anti-cheat flags.
TRACEHANDLE g_session = 0, g_trace = 0;
std::thread g_consumer;
std::atomic<bool> g_stop{false};
EVENT_TRACE_PROPERTIES* g_props = nullptr;

// The event ids differ between Windows builds and between the DXGI and D3D9
// providers, so the "a frame reached the screen" event is identified by its own
// metadata rather than a hard-coded number: the display stack names that event
// Present_Stop, and Tdh hands us that name for the record in hand.
bool IsPresentStop(PEVENT_RECORD ev, USHORT* resolved) {
  if (*resolved) return ev->EventHeader.EventDescriptor.Id == *resolved;
  std::vector<BYTE> buf(4096);
  ULONG size = (ULONG)buf.size();
  ULONG rc = TdhGetEventInformation(ev, 0, nullptr, (PTRACE_EVENT_INFO)buf.data(), &size);
  if (rc == ERROR_INSUFFICIENT_BUFFER) {
    buf.resize(size);
    rc = TdhGetEventInformation(ev, 0, nullptr, (PTRACE_EVENT_INFO)buf.data(), &size);
  }
  if (rc != ERROR_SUCCESS) return false;
  auto* info = (PTRACE_EVENT_INFO)buf.data();
  bool isStop = false;
  if (info->OpcodeNameOffset) {
    const wchar_t* nm = (const wchar_t*)(buf.data() + info->OpcodeNameOffset);
    if (wcscmp(nm, L"Present_Stop") == 0) isStop = true;
  }
  if (isStop) *resolved = ev->EventHeader.EventDescriptor.Id;
  return isStop;
}

// Per-process present counters. Counting every process (not just the filtered
// one) is what makes detection general: any program that is really drawing
// frames shows up here, whatever its executable is called.
std::mutex g_pcMu;
std::unordered_map<uint32_t, long long> g_pc;

void WINAPI OnEvent(PEVENT_RECORD ev) {
  if (!ev) return;
  static USHORT dxgiStop = 0, d3d9Stop = 0;
  USHORT* slot = &dxgiStop;
  if (IsEqualGUID(ev->EventHeader.ProviderId, kD3d9Provider)) slot = &d3d9Stop;
  if (!IsPresentStop(ev, slot)) return;
  const uint32_t pid = ev->EventHeader.ProcessId;
  {
    std::lock_guard<std::mutex> lk(g_pcMu);
    g_pc[pid] += 1;
  }
  if (pid == g_pid.load()) g_frameCount.fetch_add(1, std::memory_order_relaxed);
}

ULONG WINAPI OnBuffer(PEVENT_TRACE_LOGFILE) { return g_stop.load() ? 0 : 1; }

void ConsumerLoop() {
  EVENT_TRACE_LOGFILE lf{};
  lf.LoggerName = const_cast<LPWSTR>(L"FlowLockFrames");
  lf.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
  lf.EventRecordCallback = OnEvent;
  TRACEHANDLE h = OpenTrace(&lf);
  if (h == INVALID_PROCESSTRACE_HANDLE) return;
  g_trace = h;
  ProcessTrace(&h, 1, nullptr, nullptr);
  CloseTrace(h);
  g_trace = 0;
}

// ---- GPU load: the documented "GPU Engine" performance counters (PDH) ----
// The same counters Task Manager shows. Per engine type (3D, compute, copy,
// video) the per-process figures are summed and the busiest type is reported.
// Instances appear as processes start, so the query is rebuilt every 15 s.
// -1 when the PC does not publish the counters.
double ReadGpuPct() {
  static PDH_HQUERY q = nullptr;
  static PDH_HCOUNTER c = nullptr;
  static ULONGLONG built = 0;
  static double last = -1;
  static int failures = 0;
  const ULONGLONG now = GetTickCount64();
  if (failures > 3) return -1;
  if (!q || now - built > 15000) {
    if (q) { PdhCloseQuery(q); q = nullptr; c = nullptr; }
    if (PdhOpenQueryW(nullptr, 0, &q) != ERROR_SUCCESS) { q = nullptr; failures++; return last; }
    if (PdhAddEnglishCounterW(q, L"\\GPU Engine(*)\\Utilization Percentage", 0, &c) != ERROR_SUCCESS) {
      PdhCloseQuery(q); q = nullptr; c = nullptr; failures++; return -1;
    }
    PdhCollectQueryData(q);
    built = now;
    return last;
  }
  if (PdhCollectQueryData(q) != ERROR_SUCCESS) return last;
  DWORD bytes = 0, items = 0;
  PDH_STATUS st = PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &bytes, &items, nullptr);
  if (st != (PDH_STATUS)PDH_MORE_DATA || !bytes) return last;
  std::vector<char> buf(bytes);
  auto* arr = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
  if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &bytes, &items, arr) != ERROR_SUCCESS) return last;
  // Group by adapter (luid) and engine type so a hybrid laptop's integrated GPU
  // is never added to the discrete one. The busiest group is reported.
  std::unordered_map<std::wstring, double> groups;
  bool any = false;
  for (DWORD i = 0; i < items; i++) {
    if (arr[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && arr[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
    std::wstring n = arr[i].szName ? arr[i].szName : L"";
    size_t lp = n.find(L"luid_");
    size_t ep = n.find(L"_eng_");
    size_t tp = n.find(L"engtype_");
    if (lp == std::wstring::npos || tp == std::wstring::npos) continue;
    std::wstring luid = n.substr(lp, ep != std::wstring::npos && ep > lp ? ep - lp : 0);
    std::wstring type = n.substr(tp);
    if (type != L"engtype_3D" && type != L"engtype_Compute" && type != L"engtype_VideoDecode" && type != L"engtype_Copy") continue;
    groups[luid + L"|" + type] += arr[i].FmtValue.doubleValue;
    any = true;
  }
  if (!any) return last;
  double m = 0;
  for (auto& kv : groups) m = std::max(m, kv.second);
  last = m > 100 ? 100 : (m < 0 ? 0 : m);
  return last;
}

// Temperature (WMI) and GPU (PDH) take milliseconds and can stall, so they run on
// their own thread once a second; Read() only picks up the latest numbers.
std::atomic<double> g_temp{-1}, g_gpu{-1};
std::atomic<bool> g_slowRun{false};
std::thread g_slow;
void SlowLoop() {
  while (g_slowRun.load()) {
    g_temp = ReadThermalZone();
    g_gpu = ReadGpuPct();
    for (int i = 0; i < 10 && g_slowRun.load(); i++) Sleep(100);
  }
}

}  // namespace

void StopSensors() {
  if (g_slowRun.exchange(false) && g_slow.joinable()) g_slow.join();
}

Snapshot Read(uint32_t gamePid) {
  Snapshot s;
  s.cpuPct = CpuLoad();
  MEMORYSTATUSEX ms{};
  ms.dwLength = sizeof(ms);
  if (GlobalMemoryStatusEx(&ms)) {
    s.ramPct = (double)ms.dwMemoryLoad;
    s.ramTotalMb = (double)ms.ullTotalPhys / (1024.0 * 1024.0);
    s.ramUsedMb = (double)(ms.ullTotalPhys - ms.ullAvailPhys) / (1024.0 * 1024.0);
  }
  s.gameRamMb = GameWorkingSetMb(gamePid);
  if (!g_slowRun.exchange(true)) {
    if (g_slow.joinable()) g_slow.join();
    g_slow = std::thread(SlowLoop);
  }
  s.cpuTempC = g_temp.load();
  s.gpuPct = g_gpu.load();
  static long long prevFrames = 0;
  static ULONGLONG prevTick = 0;
  long long frames = g_frameCount.load(std::memory_order_relaxed);
  ULONGLONG now = GetTickCount64();
  if (g_etwRunning.load() && prevTick && now > prevTick) {
    double dt = (double)(now - prevTick) / 1000.0;
    long long d = frames - prevFrames;
    if (d > 0) s.fps = (double)d / dt;
    else s.fps = 0;
    s.fpsSource = "etw";
  }
  prevFrames = frames;
  prevTick = now;
  return s;
}

void SetFrameTimingPid(uint32_t pid) { g_pid.store(pid); }

std::vector<uint32_t> PresentingPids(double minFps) {
  static std::unordered_map<uint32_t, long long> prev;
  static ULONGLONG prevTick = 0;
  static std::vector<uint32_t> cached;
  ULONGLONG now = GetTickCount64();
  if (prevTick && now - prevTick < 700) return cached;
  std::unordered_map<uint32_t, long long> cur;
  {
    std::lock_guard<std::mutex> lk(g_pcMu);
    cur = g_pc;
  }
  std::vector<uint32_t> hot;
  if (prevTick) {
    double dt = (double)(now - prevTick) / 1000.0;
    if (dt > 0) {
      for (const auto& kv : cur) {
        auto it = prev.find(kv.first);
        long long d = it == prev.end() ? kv.second : kv.second - it->second;
        if (d <= 0) continue;
        if ((double)d / dt >= minFps) hot.push_back(kv.first);
      }
    }
  }
  prev = cur;
  prevTick = now;
  cached = hot;
  return hot;
}

bool StartFrameTiming() {
  if (g_etwRunning.load()) return true;
  const size_t sz = sizeof(EVENT_TRACE_PROPERTIES) + 64 * sizeof(wchar_t);
  g_props = (EVENT_TRACE_PROPERTIES*)calloc(1, sz);
  if (!g_props) return false;
  g_props->Wnode.BufferSize = (ULONG)sz;
  g_props->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
  g_props->Wnode.ClientContext = 1;  // QPC
  g_props->LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
  g_props->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
  // A session name of our own, so a failure never disturbs PresentMon or the
  // system's own sessions.
  ULONG rc = StartTraceW(&g_session, L"FlowLockFrames", g_props);
  if (rc != ERROR_SUCCESS && rc != ERROR_ALREADY_EXISTS) {
    free(g_props);
    g_props = nullptr;
    return false;
  }
  for (const GUID* p : {&kDxgiProvider, &kD3d9Provider}) {
    ENABLE_TRACE_PARAMETERS etp{};
    etp.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
    EnableTraceEx2(g_session, p, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, 0, 0, 0, &etp);
  }
  g_stop.store(false);
  g_etwRunning.store(true);
  g_consumer = std::thread(ConsumerLoop);
  return true;
}

void StopFrameTiming() {
  if (!g_etwRunning.exchange(false)) return;
  g_stop.store(true);
  if (g_session) {
    EVENT_TRACE_PROPERTIES* p = (EVENT_TRACE_PROPERTIES*)calloc(
        1, sizeof(EVENT_TRACE_PROPERTIES) + 64 * sizeof(wchar_t));
    if (p) {
      p->Wnode.BufferSize = (ULONG)(sizeof(EVENT_TRACE_PROPERTIES) + 64 * sizeof(wchar_t));
      p->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
      p->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
      ControlTraceW(g_session, L"FlowLockFrames", p, EVENT_TRACE_CONTROL_STOP);
      free(p);
    }
    g_session = 0;
  }
  if (g_consumer.joinable()) g_consumer.join();
  if (g_props) { free(g_props); g_props = nullptr; }
}

}  // namespace sensors
