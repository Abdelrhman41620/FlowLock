#include "core/vpn.h"
#include "core/tunnelmask.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/netguard.h"
#include "core/relays.h"
#include "core/tunnel.h"

namespace vpn {
namespace {

std::mutex g_m;
State g_state = State::NoProvider;
std::string g_errKey;
std::thread g_worker;
std::thread g_watch;
std::atomic<bool> g_busy{false};
std::atomic<bool> g_cancel{false};
std::atomic<bool> g_watchStop{false};
std::string g_relayHost;  // guarded by g_m
netguard::Snapshot g_snap;

void SetState(State s, const std::string& errKey) {
  std::lock_guard<std::mutex> lk(g_m);
  g_state = s;
  g_errKey = errKey;
  if (s != State::Connected) {
    g_relayHost.clear();
    tunnelmask::Clear();
  }
}

void SetRelayHost(const std::string& host) {
  std::lock_guard<std::mutex> lk(g_m);
  g_relayHost = host;
}

// Watches a tunnel that is supposed to be up. If it goes away without being
// asked, the connection is put back immediately and the tab says it dropped.
void Watchdog() {
  while (!g_watchStop) {
    Sleep(2000);
    if (g_watchStop) break;
    if (tunnel::Alive()) continue;
    std::string note;
    netguard::Repair(g_snap, note);
    SetState(State::Error, "vpn_e_dropped");
    break;
  }
}

void ConnectWorker(std::string code) {
  vpngate::Relay relay;
  if (!relays::PickRelay(code, relay)) {
    SetState(State::Error, "vpn_e_norelay");
    g_busy = false;
    return;
  }
  // Not every published relay answers every transport. The published order is
  // the only evidence about which ones do, so the attempts follow it, and the
  // best-by-ping relay goes first.
  std::vector<vpngate::Relay> cands;
  for (const auto& r : relays::Relays())
    if (r.countryCode == code && !r.config.empty()) cands.push_back(r);
  std::sort(cands.begin(), cands.end(),
            [](const vpngate::Relay& a, const vpngate::Relay& b) { return a.seq < b.seq; });
  // Published order first, because that is the order the relay that answered
  // L2TP came from; the ping ranking is only used when the list has nothing.
  std::vector<vpngate::Relay> tries;
  for (const auto& r : cands) {
    if (tries.size() >= 4) break;
    tries.push_back(r);
  }
  if (tries.empty()) tries.push_back(relay);
  std::string errKey;
  bool up = false;
  std::string usedHost;
  for (const auto& r : tries) {
    if (g_cancel) break;
    tunnelmask::Set(r.ip);
    if (tunnel::Up(r, errKey)) {
      up = true;
      usedHost = r.ip;
      break;
    }
  }
  if (!up) {
    tunnel::Down();
    std::string note;
    netguard::Repair(g_snap, note);
    SetState(State::Error, errKey.empty() ? "vpn_e_tunnel" : errKey);
    g_busy = false;
    return;
  }
  // It is only connected once the tunnel actually carries traffic: DNS resolves
  // and a real HTTPS request answers through it. Right after a dial the pushed
  // routes and DNS can take a moment to settle, so it is given up to 20 seconds
  // rather than being called a failure on the first try.
  bool ok = false;
  for (int i = 0; i < 20; i++) {
    if (netguard::InternetOk() && !netguard::PublicIp().empty()) {
      ok = true;
      break;
    }
    Sleep(1000);
  }
  if (!ok) {
    tunnel::Down();
    std::string note;
    const bool back = netguard::Repair(g_snap, note);
    SetState(State::Error, back ? "vpn_e_tunnel" : "vpn_e_route");
    g_busy = false;
    return;
  }
  SetRelayHost(usedHost);
  SetState(State::Connected, "");
  g_watchStop = false;
  if (g_watch.joinable()) g_watch.join();
  g_watch = std::thread(Watchdog);
  g_busy = false;
}

void DisconnectWorker() {
  g_watchStop = true;
  if (g_watch.joinable()) g_watch.join();
  tunnel::Down();
  std::string note;
  const bool back = netguard::Repair(g_snap, note);
  SetState(back ? State::Ready : State::Error, back ? "" : "vpn_e_route");
  g_busy = false;
}

}  // namespace

std::string LocationId() { return relays::SelectedCode(); }

void SelectLocation(const std::string& code) { relays::Select(code); }

bool Configured() { return ProblemKey()[0] == '\0'; }

const char* ProblemKey() {
  const relays::Snapshot s = relays::Current();
  if (!s.have) return "vpn_e_nolist";
  if (relays::SelectedCode().empty()) return "vpn_e_nocountry";
  if (relays::MissingRelay()) return "vpn_e_norelay";
  return "";
}

bool Start(const std::string& code) {
  if (g_busy) return false;
  const std::string use = code.empty() ? relays::SelectedCode() : code;
  if (use.empty() || !Configured()) return false;
  if (g_worker.joinable()) g_worker.join();
  // Snapshot before anything moves, so the repair path has something to put back.
  g_snap = netguard::Take();
  g_cancel = false;
  g_busy = true;
  SetState(State::Connecting, "");
  g_worker = std::thread(ConnectWorker, use);
  return true;
}

void Stop() {
  State s;
  {
    std::lock_guard<std::mutex> lk(g_m);
    s = g_state;
  }
  if (s == State::NoProvider || s == State::Ready) return;
  g_cancel = true;
  if (g_busy) return;
  if (g_worker.joinable()) g_worker.join();
  g_busy = true;
  SetState(State::Connecting, "");
  g_worker = std::thread(DisconnectWorker);
}

State GetState() {
  if (!Configured()) return State::NoProvider;
  std::lock_guard<std::mutex> lk(g_m);
  return g_state == State::NoProvider ? State::Ready : g_state;
}

void Shutdown() {
  g_watchStop = true;
  g_cancel = true;
  if (g_watch.joinable()) g_watch.join();
  if (g_worker.joinable()) g_worker.join();
}

const char* ErrorKey() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_errKey.c_str();
}

std::string RelayHost() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_state == State::Connected ? g_relayHost : std::string();
}

}  // namespace vpn
