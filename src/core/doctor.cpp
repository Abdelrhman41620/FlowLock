#include "core/doctor.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>
#include "nlohmann/json.hpp"
#include "util.h"

namespace {
const double kLossPct = 1.5;  // at or above this, we call it packet loss
const int kMinSamples = 20;

bool Loses(const DoctorTarget& t) { return t.sent >= kMinSamples && t.lossPct() >= kLossPct; }
bool Silent(const DoctorTarget& t) { return t.sent >= 8 && t.lossPct() >= 90.0; }
}  // namespace

Verdict Judge(const DoctorInput& in) {
  if (Silent(in.net[0]) && Silent(in.net[1])) return Verdict::NoReplies;
  if (in.net[0].sent < kMinSamples || in.net[1].sent < kMinSamples) return Verdict::TooShort;
  if (in.haveGateway && !Silent(in.gw) && Loses(in.gw)) return in.wifi ? Verdict::LocalWifi : Verdict::LocalWired;
  bool a = Loses(in.net[0]) && !Silent(in.net[0]);
  bool b = Loses(in.net[1]) && !Silent(in.net[1]);
  if (a && b) return Verdict::RouterOrIsp;
  if (a || b) return Verdict::OneRoute;
  bool spiky = in.net[0].jitter > 20 || in.net[1].jitter > 20 ||
               (in.haveGateway && in.gw.sent >= kMinSamples && (in.gw.jitter > 12 || in.gw.maxMs > 100));
  return spiky ? Verdict::Spikes : Verdict::Healthy;
}

const char* VerdictKey(Verdict v) {
  switch (v) {
    case Verdict::TooShort: return "doc_v_short";
    case Verdict::NoReplies: return "doc_v_none";
    case Verdict::LocalWifi: return "doc_v_wifi";
    case Verdict::LocalWired: return "doc_v_wired";
    case Verdict::RouterOrIsp: return "doc_v_router";
    case Verdict::OneRoute: return "doc_v_route";
    case Verdict::Spikes: return "doc_v_spikes";
    case Verdict::Healthy: return "doc_v_ok";
    default: return "doc_v_idle";
  }
}

static void Stats(DoctorTarget& t, const std::vector<float>& r) {
  t.sent = (int)r.size();
  t.lost = 0;
  double sum = 0, jit = 0, mx = 0;
  int n = 0, jn = 0;
  float prev = -1;
  for (float v : r) {
    if (v < 0) { t.lost++; continue; }
    sum += v; n++;
    mx = std::max(mx, (double)v);
    if (prev >= 0) { jit += std::fabs(v - prev); jn++; }
    prev = v;
  }
  t.avg = n ? sum / n : 0;
  t.jitter = jn ? jit / jn : 0;
  t.maxMs = mx;
}

// Finds the adapter that carries the default route: its gateway and whether it is Wi-Fi.
static void FindRoute(std::string& gwAddr, bool& wifi, std::string& name) {
  gwAddr.clear();
  wifi = false;
  DWORD idx = 0;
  in_addr probe;
  inet_pton(AF_INET, "1.1.1.1", &probe);
  if (GetBestInterface(probe.S_un.S_addr, &idx) != NO_ERROR) return;
  ULONG size = 16 * 1024;
  std::vector<char> buf(size);
  ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
  if (rc == ERROR_BUFFER_OVERFLOW) {
    buf.resize(size);
    rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
  }
  if (rc != NO_ERROR) return;
  for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
    if (a->IfIndex != idx) continue;
    wifi = a->IfType == IF_TYPE_IEEE80211;
    if (a->FriendlyName) name = Narrow(a->FriendlyName);
    for (auto* g = a->FirstGatewayAddress; g; g = g->Next) {
      if (g->Address.lpSockaddr && g->Address.lpSockaddr->sa_family == AF_INET) {
        char s[64];
        inet_ntop(AF_INET, &((sockaddr_in*)g->Address.lpSockaddr)->sin_addr, s, sizeof s);
        gwAddr = s;
        return;
      }
    }
  }
}

void Doctor::start(int seconds) {
  if (running_) return;
  cancel();
  running_ = true;
  stop_ = false;
  done_ = false;
  progress_ = 0;
  th_ = std::thread(&Doctor::run, this, seconds);
}

void Doctor::cancel() {
  stop_ = true;
  if (th_.joinable()) th_.join();
  running_ = false;
}

void Doctor::run(int seconds) {
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
  std::string gw, name;
  bool wifi = false;
  FindRoute(gw, wifi, name);
  {
    std::lock_guard<std::mutex> lk(m_);
    adapter_ = name;
    wifi_ = wifi;
    haveGw_ = !gw.empty();
    for (auto& r : rtt_) r.clear();
    t_[0] = DoctorTarget{"router", gw};
    t_[1] = DoctorTarget{"cloudflare", "1.1.1.1"};
    t_[2] = DoctorTarget{"google", "8.8.8.8"};
  }
  HANDLE icmp = IcmpCreateFile();
  IPAddr addrs[3] = {0, 0, 0};
  for (int i = 0; i < 3; i++) {
    in_addr ia;
    if (!t_[i].addr.empty() && inet_pton(AF_INET, t_[i].addr.c_str(), &ia) == 1) addrs[i] = ia.S_un.S_addr;
  }
  auto t0 = std::chrono::steady_clock::now();
  const char payload[32] = "FlowLockDoctorPayload0123456789";
  while (!stop_) {
    auto now = std::chrono::steady_clock::now();
    double el = std::chrono::duration<double>(now - t0).count();
    if (el >= seconds) break;
    progress_ = (float)(el / seconds);
    for (int i = 0; i < 3 && !stop_; i++) {
      if (!addrs[i] || icmp == INVALID_HANDLE_VALUE) continue;
      char reply[sizeof(ICMP_ECHO_REPLY) + 64];
      DWORD n = IcmpSendEcho(icmp, addrs[i], (LPVOID)payload, sizeof(payload), nullptr, reply, sizeof(reply), 500);
      float ms = -1;
      if (n > 0 && ((ICMP_ECHO_REPLY*)reply)->Status == IP_SUCCESS) ms = (float)((ICMP_ECHO_REPLY*)reply)->RoundTripTime;
      std::lock_guard<std::mutex> lk(m_);
      rtt_[i].push_back(ms);
    }
    for (int i = 0; i < 4 && !stop_; i++) Sleep(100);  // about two rounds per second
  }
  if (icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(icmp);
  WSACleanup();
  progress_ = 1;
  done_ = !stop_;
  running_ = false;
}

void Doctor::demo(int sc) {
  std::lock_guard<std::mutex> lk(m_);
  demo_ = true;
  haveGw_ = true;
  wifi_ = sc == 2;
  adapter_ = "Demo";
  t_[0] = DoctorTarget{"router", "192.168.1.1"};
  t_[1] = DoctorTarget{"cloudflare", "1.1.1.1"};
  t_[2] = DoctorTarget{"google", "8.8.8.8"};
  for (int i = 0; i < 3; i++) {
    rtt_[i].clear();
    for (int k = 0; k < 90; k++) {
      bool lose = (sc == 1 && i > 0 && k % 16 == 3) || (sc == 2 && k % 14 == 5);
      float base = i == 0 ? 3.f : 28.f;
      rtt_[i].push_back(lose ? -1.f : base + (float)(k % 4));
    }
  }
  progress_ = 1;
  done_ = true;
}

DoctorSnapshot Doctor::snapshot() {
  DoctorSnapshot s;
  std::lock_guard<std::mutex> lk(m_);
  s.running = running_;
  s.demo = demo_;
  s.done = done_;
  s.progress = progress_;
  s.adapter = adapter_;
  s.in.haveGateway = haveGw_;
  s.in.wifi = wifi_;
  DoctorTarget* dst[3] = {&s.in.gw, &s.in.net[0], &s.in.net[1]};
  for (int i = 0; i < 3; i++) {
    *dst[i] = t_[i];
    Stats(*dst[i], rtt_[i]);
  }
  s.verdict = s.done ? Judge(s.in) : (s.running ? Verdict::None : Verdict::None);
  return s;
}

std::string DoctorJson(const DoctorSnapshot& s) {
  nlohmann::json j;
  auto t = [](const DoctorTarget& x) {
    return nlohmann::json{{"label", x.label}, {"addr", x.addr}, {"sent", x.sent}, {"lost", x.lost},
                          {"lossPct", x.lossPct()}, {"avgMs", x.avg}, {"jitterMs", x.jitter}, {"maxMs", x.maxMs}};
  };
  j["done"] = s.done;
  j["adapter"] = s.adapter;
  j["wifi"] = s.in.wifi;
  j["haveGateway"] = s.in.haveGateway;
  j["router"] = t(s.in.gw);
  j["cloudflare"] = t(s.in.net[0]);
  j["google"] = t(s.in.net[1]);
  j["verdict"] = VerdictKey(s.verdict);
  return j.dump(2);
}
