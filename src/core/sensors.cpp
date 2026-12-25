#include "core/sensors.h"
#include "core/temp_pick.h"
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tdh.h>
#include <comdef.h>
#include <wbemidl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

// The display stack's own providers. DxgKrnl is the one every modern present
// reaches (D3D11, D3D12, Vulkan, flip-model); DXGI is the swap-chain layer and
// D3D9 the older runtime. The D3D9 GUID here is the documented one; the value
// this file used before was not that provider, so its events never arrived.
const GUID kDxgKrnlProvider = {0x802EC45A, 0x1E99, 0x4B83, {0x99, 0x20, 0x87, 0xC9, 0x82, 0x77, 0xBA, 0x9D}};
const GUID kDxgiProvider = {0xCA11C036, 0x0102, 0x4A2D, {0xA6, 0xAD, 0xF0, 0x3C, 0xFE, 0xD5, 0xD3, 0xC9}};
const GUID kD3d9Provider = {0x783ACA0A, 0x790E, 0x4D7F, {0x84, 0x51, 0xAA, 0x85, 0x05, 0x11, 0xC6, 0xB9}};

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

// ---- CPU temperature -----------------------------------------------------
// Windows publishes no CPU temperature API, so this reads the two sources a
// machine can actually offer, closest to the silicon first:
//
//  1. LibreHardwareMonitor or OpenHardwareMonitor, when the machine already runs
//     one. Its CPU package sensor is the die itself; that program brings its own
//     signed driver, so nothing is added here and no anti-cheat surface changes.
//  2. The ACPI thermal zones the firmware publishes. There can be several and
//     they are not all the CPU: a board may publish a skin sensor, a battery
//     zone, or a value that simply repeats a trip point forever. That last case
//     is the "stuck at 96" reading: the old code took the first zone that
//     answered and showed it as the CPU.
//
// Which zone is the CPU is decided by behaviour, not by its name, in TempPick:
// the zone that moves when the load moves is the one reading something real. If
// none of them move while the load does, this returns -1 and the overlay shows a
// dash rather than a confident wrong number.
template <typename F>
void WmiEach(const wchar_t* ns, const wchar_t* wql, F&& fn) {
  IWbemLocator* loc = nullptr;
  IWbemServices* svc = nullptr;
  IEnumWbemClassObject* en = nullptr;
  if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
                              (void**)&loc)))
    return;
  BSTR bns = SysAllocString(ns);
  if (SUCCEEDED(loc->ConnectServer(bns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &svc))) {
    CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                      RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    BSTR lang = SysAllocString(L"WQL");
    BSTR q = SysAllocString(wql);
    if (SUCCEEDED(svc->ExecQuery(lang, q, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en))) {
      IWbemClassObject* obj = nullptr;
      ULONG got = 0;
      while (en && S_OK == en->Next(WBEM_INFINITE, 1, &obj, &got) && got) {
        fn(obj);
        obj->Release();
        obj = nullptr;
      }
    }
    SysFreeString(lang);
    SysFreeString(q);
  }
  SysFreeString(bns);
  if (en) en->Release();
  if (svc) svc->Release();
  loc->Release();
}

std::wstring WmiStr(IWbemClassObject* o, const wchar_t* field) {
  VARIANT v;
  VariantInit(&v);
  std::wstring out;
  if (SUCCEEDED(o->Get(field, 0, &v, nullptr, nullptr)) && v.vt == VT_BSTR && v.bstrVal) out = v.bstrVal;
  VariantClear(&v);
  return out;
}

bool WmiInt(IWbemClassObject* o, const wchar_t* field, long* out) {
  VARIANT v;
  VariantInit(&v);
  bool ok = false;
  if (SUCCEEDED(o->Get(field, 0, &v, nullptr, nullptr))) {
    if (v.vt == VT_I4) { *out = v.lVal; ok = true; }
    else if (v.vt == VT_UI4) { *out = (long)v.ulVal; ok = true; }
  }
  VariantClear(&v);
  return ok;
}

bool WmiDouble(IWbemClassObject* o, const wchar_t* field, double* out) {
  VARIANT v;
  VariantInit(&v);
  bool ok = false;
  if (SUCCEEDED(o->Get(field, 0, &v, nullptr, nullptr))) {
    if (v.vt == VT_R8) { *out = v.dblVal; ok = true; }
    else if (v.vt == VT_R4) { *out = (double)v.fltVal; ok = true; }
    else if (v.vt == VT_I4) { *out = (double)v.lVal; ok = true; }
  }
  VariantClear(&v);
  return ok;
}

// A monitor program's own CPU sensor, when one is running. -1 when absent.
double ReadMonitorTemp() {
  static double cached = -1;
  static ULONGLONG lastTry = 0;
  const ULONGLONG now = GetTickCount64();
  if (lastTry && now - lastTry < 2000) return cached;
  lastTry = now;
  cached = -1;
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool didInit = SUCCEEDED(hr) || hr == S_FALSE;
  if (hr == RPC_E_CHANGED_MODE) return cached;
  const wchar_t* kNamespaces[2] = {L"ROOT\\LibreHardwareMonitor", L"ROOT\\OpenHardwareMonitor"};
  for (int i = 0; i < 2 && cached < 0; i++) {
    double best = -1;
    int bestRank = 0;
    WmiEach(kNamespaces[i], L"SELECT Name, SensorType, Value FROM Sensor", [&](IWbemClassObject* o) {
      if (WmiStr(o, L"SensorType") != L"Temperature") return;
      const std::wstring n = WmiStr(o, L"Name");
      double v = 0;
      if (!WmiDouble(o, L"Value", &v) || !(v > -20.0 && v < 125.0)) return;
      // The package is the CPU; cores are a close second; anything naming the
      // GPU, a drive or the board is not the number we want.
      int rank = 0;
      if (n.find(L"CPU Package") != std::wstring::npos) rank = 4;
      else if (n.find(L"Core Average") != std::wstring::npos) rank = 3;
      else if (n.find(L"CPU Cores") != std::wstring::npos) rank = 3;
      else if (n.find(L"Core Max") != std::wstring::npos) rank = 2;
      else if (n.find(L"CPU") != std::wstring::npos || n.find(L"Tctl") != std::wstring::npos) rank = 1;
      if (rank == 0) return;
      if (rank > bestRank || (rank == bestRank && v > best)) { bestRank = rank; best = v; }
    });
    if (best > 0) cached = best;
  }
  if (didInit) CoUninitialize();
  return cached;
}

// Every thermal zone the firmware publishes, minus the ones that are not
// readings: a zone reporting its own trip point is the firmware telling us where
// it would throttle, not how warm the chip is.
std::vector<ZoneSample> ReadAcpiZones() {
  std::vector<ZoneSample> out;
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool didInit = SUCCEEDED(hr) || hr == S_FALSE;
  if (hr == RPC_E_CHANGED_MODE) return out;
  WmiEach(L"ROOT\\WMI",
          L"SELECT InstanceName, CurrentTemperature, PassiveTripPoint, CriticalTripPoint "
          L"FROM MSAcpi_ThermalZoneTemperature",
          [&](IWbemClassObject* o) {
            long t = 0;
            if (!WmiInt(o, L"CurrentTemperature", &t)) return;
            const double c = (double)t / 10.0 - 273.15;
            long trip = 0;
            if (WmiInt(o, L"PassiveTripPoint", &trip) && trip > 0) {
              const double pc = (double)trip / 10.0 - 273.15;
              if (std::fabs(pc - c) < 0.3) return;
            }
            if (WmiInt(o, L"CriticalTripPoint", &trip) && trip > 0) {
              const double cc = (double)trip / 10.0 - 273.15;
              if (std::fabs(cc - c) < 0.3) return;
            }
            std::wstring name = WmiStr(o, L"InstanceName");
            if (name.empty()) name = L"zone";
            out.push_back({name, c});
          });
  if (didInit) CoUninitialize();
  return out;
}

// Deliberately does not open the game process at all. Reading its memory would need
// a handle with PROCESS_VM_READ on the game, which is the one thing an overlay on a
// protected game should never ask for. The overlay shows whole-machine RAM instead.
double GameWorkingSetMb(uint32_t) { return -1; }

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
std::atomic<double> g_load{-1};   // the last CPU load Read() saw, for the picker
std::atomic<bool> g_slowRun{false};
std::thread g_slow;
void SlowLoop() {
  TempPick pick;
  while (g_slowRun.load()) {
    // A monitor program's package sensor first; the firmware's zones only when
    // there is no better source, and then only if one of them behaves like a
    // reading.
    double t = ReadMonitorTemp();
    if (t < 0) {
      pick.Observe(ReadAcpiZones(), g_load.load());
      t = pick.Value();
    }
    g_temp = t;
    g_gpu = ReadGpuPct();
    for (int i = 0; i < 10 && g_slowRun.load(); i++) Sleep(100);
  }
}

// ---- Frame timing: ETW on the display stack's own providers --------------
// This is how PresentMon measures frames, and it is read-only: we subscribe to
// events the graphics stack already emits. Nothing is injected into the game and
// nothing hooks the game's Present, which is what anti-cheat flags.
//
// Three providers can carry "a frame reached the screen": DxgKrnl (every D3D11,
// D3D12, Vulkan and flip-model present on modern Windows), DXGI (the swap-chain
// layer) and D3D9 (the older runtime). A D3D9 game reports the same frame in more
// than one of them, so a process's rate is the busiest single provider, never the
// sum, or a game would read double its real frame rate.
const GUID* const kProviders[3] = {&kDxgKrnlProvider, &kDxgiProvider, &kD3d9Provider};
const wchar_t* const kProviderNames[3] = {L"Microsoft-Windows-DxgKrnl", L"Microsoft-Windows-DXGI",
                                          L"Microsoft-Windows-D3D9"};

TRACEHANDLE g_session = 0;
std::atomic<TRACEHANDLE> g_trace{0};
std::thread g_consumer;
std::atomic<bool> g_stop{false};
EVENT_TRACE_PROPERTIES* g_props = nullptr;
ULONG g_startRc = 0;
ULONG g_enableRc[3] = {0, 0, 0};
std::atomic<long long> g_events{0};    // every event the enabled providers sent
std::atomic<long long> g_presents{0};  // events matched as "a frame reached the screen"
// PresentMon's shape for the same job: a session buffer measured in tens of
// kilobytes, and a keyword mask per provider so the kernel stops sending what
// we would only throw away. The masks here are learned, not guessed: a present
// is identified by the event's own metadata (task and opcode), not by a
// build-specific id, so the keywords that carried one are collected from the
// events that passed that test, and a provider is narrowed to them. If a
// narrowed provider then sends no present for a while it is widened back, so a
// wrong mask can cost frames for half a minute, never for the session.
std::atomic<uint64_t> g_presentKw[3];   // keywords a present has been seen under
std::atomic<uint64_t> g_appliedKw[3];   // the mask the provider is enabled with now
std::atomic<unsigned long long> g_lastPresent[3];

int ProviderIndex(const GUID& g) {
  for (int i = 0; i < 3; i++)
    if (IsEqualGUID(g, *kProviders[i])) return i;
  return -1;
}

// The event ids differ between Windows builds and between the providers, so the
// event is identified by its own metadata rather than a hard-coded number. The
// names come from the manifest, and the inventory from the first Windows run
// showed what they really are: DxgKrnl carries task "Present" with an Info
// opcode, and DXGI carries task "Present" and task "IDXGISwapChain_Present"
// with Start and Stop around it. One frame is one Stop (or one Info), so Start
// is skipped; PresentHistory is the desktop compositor's own copy and is left
// out, otherwise the desktop would look like a game drawing frames.
std::wstring SafeName(const std::vector<BYTE>& buf, ULONG off) {
  if (!off || off >= buf.size()) return std::wstring();
  const wchar_t* p = (const wchar_t*)(buf.data() + off);
  const size_t room = (buf.size() - off) / sizeof(wchar_t);
  size_t n = 0;
  while (n < room && p[n]) n++;
  return std::wstring(p, n);
}

struct PresentIds {
  bool done = false;
  bool present = false;
};
std::unordered_map<uint32_t, PresentIds> g_presentIds;  // (provider << 16) | event id

bool IsPresentStop(PEVENT_RECORD ev, USHORT* /*resolved*/) {
  const int prov = ProviderIndex(ev->EventHeader.ProviderId);
  if (prov < 0) return false;
  const USHORT id = ev->EventHeader.EventDescriptor.Id;
  // The ids the inventory on the Windows runner showed, twice: DxgKrnl reports
  // one Present per frame as 184, and DXGI reports the swap chain's Present as
  // 43. DXGI's other present event (179, IDXGISwapChain_Present) wraps the same
  // frame, and DxgKrnl's PresentHistory is the desktop compositor's copy, so
  // neither is counted; counting them is what made the rate four times the real
  // one. Anything else falls back to the manifest name, for a provider whose ids
  // move between Windows builds.
  if (prov == 0 && id == 184) return true;
  if (prov == 1 && id == 43) return true;
  const uint32_t key = ((uint32_t)prov << 16) | id;
  auto it = g_presentIds.find(key);
  if (it != g_presentIds.end()) return it->second.present;
  PresentIds slot;
  slot.done = true;
  slot.present = false;
  std::vector<BYTE> buf(8192);
  ULONG size = (ULONG)buf.size();
  ULONG rc = TdhGetEventInformation(ev, 0, nullptr, (PTRACE_EVENT_INFO)buf.data(), &size);
  if (rc == ERROR_INSUFFICIENT_BUFFER) {
    buf.resize(size);
    rc = TdhGetEventInformation(ev, 0, nullptr, (PTRACE_EVENT_INFO)buf.data(), &size);
  }
  if (rc == ERROR_SUCCESS) {
    auto* info = (PTRACE_EVENT_INFO)buf.data();
    const std::wstring task = SafeName(buf, info->TaskNameOffset);
    const std::wstring opcode = SafeName(buf, info->OpcodeNameOffset);
    if (task == L"Present" && opcode == L"Stop") slot.present = true;
  }
  g_presentIds[key] = slot;
  return slot.present;
}

// Per-process present counters, one map per provider. Counting every process (not
// just the filtered one) is what makes detection general: any program that is
// really drawing frames shows up here, whatever its executable is called.
std::mutex g_pcMu;
std::unordered_map<uint32_t, long long> g_pc[3];

// What actually arrives, for the frame-timing test (--fpsprobe). Off in normal
// runs: a counter that shows nothing has to be diagnosable from data.
struct InvRow {
  long long count = 0;
  UCHAR level = 0;
  ULONGLONG keyword = 0;
  std::wstring task, opcode;
  uint32_t pid = 0;
  bool present = false;
};
std::mutex g_invMu;
std::unordered_map<std::string, InvRow> g_inv;
std::atomic<bool> g_invOn{false};

std::string Nz(const std::wstring& w) {
  if (w.empty()) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s((size_t)(n > 0 ? n : 0), '\0');
  if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

void RecordInv(int prov, PEVENT_RECORD ev, bool present) {
  const std::string key = std::to_string(prov) + ":" +
                          std::to_string((int)ev->EventHeader.EventDescriptor.Id) + (present ? "P" : "");
  {
    std::lock_guard<std::mutex> lk(g_invMu);
    auto it = g_inv.find(key);
    if (it != g_inv.end()) {
      it->second.count++;
      return;
    }
    if (g_inv.size() >= 400) return;  // a chatty provider must not grow this without end
  }
  InvRow row;
  row.count = 1;
  row.level = ev->EventHeader.EventDescriptor.Level;
  row.keyword = ev->EventHeader.EventDescriptor.Keyword;
  row.pid = ev->EventHeader.ProcessId;
  row.present = present;
  std::vector<BYTE> buf(8192);
  ULONG size = (ULONG)buf.size();
  ULONG rc = TdhGetEventInformation(ev, 0, nullptr, (PTRACE_EVENT_INFO)buf.data(), &size);
  if (rc == ERROR_INSUFFICIENT_BUFFER) {
    buf.resize(size);
    rc = TdhGetEventInformation(ev, 0, nullptr, (PTRACE_EVENT_INFO)buf.data(), &size);
  }
  if (rc == ERROR_SUCCESS) {
    auto* info = (PTRACE_EVENT_INFO)buf.data();
    row.task = SafeName(buf, info->TaskNameOffset);
    row.opcode = SafeName(buf, info->OpcodeNameOffset);
  }
  std::lock_guard<std::mutex> lk(g_invMu);
  g_inv[key] = row;
}

void WINAPI OnEvent(PEVENT_RECORD ev) {
  if (!ev) return;
  static USHORT resolved[3] = {0, 0, 0};
  const int prov = ProviderIndex(ev->EventHeader.ProviderId);
  if (prov < 0) return;
  g_events.fetch_add(1, std::memory_order_relaxed);
  const bool present = IsPresentStop(ev, resolved);
  if (g_invOn.load(std::memory_order_relaxed)) RecordInv(prov, ev, present);
  if (!present) return;
  g_presents.fetch_add(1, std::memory_order_relaxed);
  g_presentKw[prov].fetch_or(ev->EventHeader.EventDescriptor.Keyword, std::memory_order_relaxed);
  g_lastPresent[prov].store(GetTickCount64(), std::memory_order_relaxed);
  const uint32_t pid = ev->EventHeader.ProcessId;
  std::lock_guard<std::mutex> lk(g_pcMu);
  g_pc[prov][pid] += 1;
}

// Enable one provider at one keyword mask. Level stays at information: a
// present is an information event, and lowering the level would drop it.
ULONG EnableProvider(int i, uint64_t keywords) {
  ENABLE_TRACE_PARAMETERS etp{};
  etp.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
  return EnableTraceEx2(g_session, kProviders[i], EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION,
                        keywords, 0, 0, &etp);
}

// Runs about once a second on the consumer thread: apply a learned mask, or
// widen one that has gone quiet. Never both in the same pass.
void TuneKeywords() {
  static unsigned long long lastRun = 0;
  const unsigned long long now = GetTickCount64();
  if (lastRun && now - lastRun < 5000) return;
  lastRun = now;
  for (int i = 0; i < 3; i++) {
    if (g_enableRc[i] != ERROR_SUCCESS) continue;
    const uint64_t want = g_presentKw[i].load(std::memory_order_relaxed);
    const uint64_t have = g_appliedKw[i].load(std::memory_order_relaxed);
    if (want && want != have) {
      if (EnableProvider(i, want) == ERROR_SUCCESS) {
        g_appliedKw[i].store(want, std::memory_order_relaxed);
        g_lastPresent[i].store(now, std::memory_order_relaxed);
      }
    } else if (have && now - g_lastPresent[i].load(std::memory_order_relaxed) > 30000) {
      if (EnableProvider(i, 0) == ERROR_SUCCESS) g_appliedKw[i].store(0, std::memory_order_relaxed);
    }
  }
}

ULONG WINAPI OnBuffer(PEVENT_TRACE_LOGFILE) {
  if (g_stop.load()) return 0;
  TuneKeywords();
  return 1;
}

void ConsumerLoop() {
  EVENT_TRACE_LOGFILE lf{};
  lf.LoggerName = const_cast<LPWSTR>(L"FlowLockFrames");
  // Raw timestamps: the consumer keeps the event time the provider stamped
  // instead of the time the record reached us, so a frame is placed where it
  // happened even when a buffer is delivered late. Same as PresentMon.
  lf.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD |
                        PROCESS_TRACE_MODE_RAW_TIMESTAMP;
  lf.EventRecordCallback = OnEvent;
  TRACEHANDLE h = OpenTrace(&lf);
  if (h == INVALID_PROCESSTRACE_HANDLE) return;
  g_trace.store(h);
  ProcessTrace(&h, 1, nullptr, nullptr);
  // Only close what this thread still owns: the stopping thread may have closed
  // it already to make ProcessTrace return.
  TRACEHANDLE expected = h;
  if (g_trace.compare_exchange_strong(expected, 0)) CloseTrace(h);
}

}  // namespace

void StopSensors() {
  if (g_slowRun.exchange(false) && g_slow.joinable()) g_slow.join();
}

Snapshot Read(uint32_t gamePid) {
  Snapshot s;
  s.cpuPct = CpuLoad();
  g_load = s.cpuPct;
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
  static long long prevP[3] = {0, 0, 0};
  static ULONGLONG prevTick = 0;
  const ULONGLONG now = GetTickCount64();
  if (g_etwRunning.load() && prevTick && now > prevTick && gamePid) {
    const double dt = (double)(now - prevTick) / 1000.0;
    long long best = 0;
    {
      std::lock_guard<std::mutex> lk(g_pcMu);
      for (int p = 0; p < 3; p++) {
        auto it = g_pc[p].find(gamePid);
        const long long cur = it == g_pc[p].end() ? 0 : it->second;
        const long long d = cur - prevP[p];
        prevP[p] = cur;
        if (d > best) best = d;
      }
    }
    s.fps = best > 0 ? (double)best / dt : 0.0;
    s.fpsSource = "etw";
  }
  prevTick = now;
  return s;
}

void SetFrameTimingPid(uint32_t pid) { g_pid.store(pid); }

std::vector<uint32_t> PresentingPids(double minFps) {
  static std::unordered_map<uint32_t, long long> prev[3];
  static ULONGLONG prevTick = 0;
  static std::vector<uint32_t> cached;
  const ULONGLONG now = GetTickCount64();
  if (prevTick && now - prevTick < 700) return cached;
  std::unordered_map<uint32_t, long long> cur[3];
  {
    std::lock_guard<std::mutex> lk(g_pcMu);
    for (int p = 0; p < 3; p++) cur[p] = g_pc[p];
  }
  std::vector<uint32_t> hot;
  if (prevTick) {
    const double dt = (double)(now - prevTick) / 1000.0;
    if (dt > 0) {
      for (int p = 0; p < 3; p++) {
        for (const auto& kv : cur[p]) {
          auto it = prev[p].find(kv.first);
          const long long d = it == prev[p].end() ? kv.second : kv.second - it->second;
          if (d <= 0) continue;
          if ((double)d / dt < minFps) continue;
          if (std::find(hot.begin(), hot.end(), kv.first) == hot.end()) hot.push_back(kv.first);
        }
      }
    }
  }
  for (int p = 0; p < 3; p++) prev[p] = cur[p];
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
  // PresentMon's buffer shape: enough room to absorb a burst without the
  // consumer falling behind, and a ceiling so a stalled consumer cannot grow
  // the session's memory without end.
  g_props->BufferSize = 64 * 1024;
  g_props->MinimumBuffers = 32;
  g_props->MaximumBuffers = 1024;
  // A session name of our own, so a failure never disturbs PresentMon or the
  // system's own sessions.
  ULONG rc = StartTraceW(&g_session, L"FlowLockFrames", g_props);
  if (rc == ERROR_ALREADY_EXISTS) {
    // A session of ours survived a crash or a hard kill. StartTrace leaves
    // g_session at 0 in that case, so every EnableTraceEx2 below would fail and
    // frames would read zero with no error anywhere. Stop the leftover and take
    // the name back.
    EVENT_TRACE_PROPERTIES* p = (EVENT_TRACE_PROPERTIES*)calloc(1, sz);
    if (p) {
      p->Wnode.BufferSize = (ULONG)sz;
      p->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
      p->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
      ControlTraceW(0, L"FlowLockFrames", p, EVENT_TRACE_CONTROL_STOP);
      free(p);
    }
    rc = StartTraceW(&g_session, L"FlowLockFrames", g_props);
  }
  g_startRc = rc;
  if (rc != ERROR_SUCCESS && rc != ERROR_ALREADY_EXISTS) {
    free(g_props);
    g_props = nullptr;
    return false;
  }
  bool anyOn = false;
  for (int i = 0; i < 3; i++) {
    // Open wide at start, so the first presents are certainly seen; TuneKeywords
    // narrows to the keywords that actually carried one, from that evidence.
    g_enableRc[i] = EnableProvider(i, 0);
    g_appliedKw[i].store(0, std::memory_order_relaxed);
    g_lastPresent[i].store(GetTickCount64(), std::memory_order_relaxed);
    if (g_enableRc[i] == ERROR_SUCCESS) anyOn = true;
  }
  if (!anyOn) {
    // Not one provider took: a consumer on this session would only ever report
    // zero frames, which is worse than saying no. Stop what we started and let
    // the caller show frame timing as unavailable.
    EVENT_TRACE_PROPERTIES* p = (EVENT_TRACE_PROPERTIES*)calloc(1, sz);
    if (p) {
      p->Wnode.BufferSize = (ULONG)sz;
      p->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
      p->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
      ControlTraceW(g_session, L"FlowLockFrames", p, EVENT_TRACE_CONTROL_STOP);
      free(p);
    }
    g_session = 0;
    free(g_props);
    g_props = nullptr;
    return false;
  }
  g_stop.store(false);
  g_etwRunning.store(true);
  g_consumer = std::thread(ConsumerLoop);
  return true;
}

void StopFrameTiming() {
  if (!g_etwRunning.exchange(false)) return;
  g_stop.store(true);
  // Closing the trace from this thread is what makes ProcessTrace return in the
  // consumer; stopping the session first and joining afterwards left the two
  // calls racing over the same handle, which is what took the probe down at
  // shutdown with 0xC0000409.
  {
    TRACEHANDLE t = g_trace.exchange(0);
    if (t) CloseTrace(t);
  }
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

void SetFrameTimingDebug(bool on) { g_invOn.store(on); }

long long PresentEvents() { return g_presents.load(); }

std::string FrameTimingReport() {
  std::string out;
  char line[512];
  std::snprintf(line, sizeof line, "ETW running=%d startRc=%lu enableRc=%lu/%lu/%lu events=%lld presents=%lld\n",
                g_etwRunning.load() ? 1 : 0, (unsigned long)g_startRc, (unsigned long)g_enableRc[0],
                (unsigned long)g_enableRc[1], (unsigned long)g_enableRc[2], g_events.load(), g_presents.load());
  out += line;
  std::vector<std::pair<std::string, InvRow>> rows;
  {
    std::lock_guard<std::mutex> lk(g_invMu);
    for (const auto& kv : g_inv) rows.push_back(kv);
  }
  std::sort(rows.begin(), rows.end(),
            [](const std::pair<std::string, InvRow>& a, const std::pair<std::string, InvRow>& b) {
              return a.second.count > b.second.count;
            });
  for (const auto& r : rows) {
    const size_t colon = r.first.find(':');
    const int prov = std::atoi(r.first.substr(0, colon).c_str());
    const std::string id = r.first.substr(colon + 1);
    std::snprintf(line, sizeof line, "  %-26s id=%-4s count=%-8lld level=%u keyword=0x%llx task=%s opcode=%s pid=%u%s\n",
                  (prov >= 0 && prov < 3) ? Nz(kProviderNames[prov]).c_str() : "?", id.c_str(), r.second.count,
                  (unsigned)r.second.level, (unsigned long long)r.second.keyword, Nz(r.second.task).c_str(),
                  Nz(r.second.opcode).c_str(), r.second.pid, r.second.present ? " [present]" : "");
    out += line;
  }
  return out;
}

}  // namespace sensors
