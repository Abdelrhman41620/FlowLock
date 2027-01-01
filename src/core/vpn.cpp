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
#include "core/ovpn.h"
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
Stage g_stage = Stage::Idle;  // guarded by g_m
std::string g_stageRelay;     // guarded by g_m
std::string g_mode = "l2tp";  // guarded by g_m: the transport a connect uses
netguard::Snapshot g_snap;
std::string g_trace;  // guarded by g_m: what the last attempt decided and got
std::string g_used;   // guarded by g_m: the transport the last attempt used

// The whole attempt has to fit inside this. Two relays, one dial each, live in
// it: a line that blocks the transport fails inside a minute and says so,
// instead of sitting on Connecting while Windows works through its own
// timeouts. There is no second transport to make room for: SSTP against these
// relays is refused by Windows either way, by address on the certificate and by
// name because the published name does not resolve (both seen on the runner),
// so an attempt here is one transport and a short wait, honestly ended.
constexpr unsigned long long kAttemptMs = 60000;

void Trace(const std::string& s) {
  std::lock_guard<std::mutex> lk(g_m);
  if (!g_trace.empty()) g_trace += " | ";
  g_trace += s;
}

void SetState(State s, const std::string& errKey) {
  std::lock_guard<std::mutex> lk(g_m);
  g_state = s;
  g_errKey = errKey;
  if (s != State::Connected) {
    g_relayHost.clear();
    tunnelmask::Clear();
  }
  if (s != State::Connecting) {
    g_stage = Stage::Idle;
    g_stageRelay.clear();
  }
}

void SetStage(Stage st, const std::string& relay) {
  std::lock_guard<std::mutex> lk(g_m);
  g_stage = st;
  g_stageRelay = relay;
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
  const unsigned long long deadline = GetTickCount64() + kAttemptMs;
  Trace("worker mode=" + Mode() + " ovpn-available=" + (ovpn::Available() ? "1" : "0"));
  vpngate::Relay relay;
  relays::Note("vpn-start " + code);
  SetStage(Stage::Picking, "");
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
  // Two relays, not four. A third and a fourth dial only stretch the wait; on a
  // line that blocks L2TP they fail the same way, and the fallback below is what
  // can still get through.
  std::vector<vpngate::Relay> tries;
  // In the OpenVPN mode a relay can refuse the login outright: VPNGate servers
  // answer AUTH_FAILED when they are full, and the same relay answers L2TP a
  // minute later. That refusal costs two or three seconds, so this mode can
  // afford to ask four relays inside the same minute. The dialler's own path
  // keeps two: there a refusal means a full dial that has to time out.
  const size_t kMaxTries = Mode() == "ovpn" ? 4 : 2;
  for (const auto& r : cands) {
    if (tries.size() >= kMaxTries) break;
    tries.push_back(r);
  }
  if (tries.empty()) tries.push_back(relay);
  std::string errKey;
  bool up = false;
  std::string usedHost;
  for (const auto& r : tries) {
    if (g_cancel || GetTickCount64() >= deadline) break;
    SetStage(Stage::SettingUp, r.ip);
    tunnelmask::Set(r.ip);
    const bool useOvpn = Mode() == "ovpn";
    {
      std::lock_guard<std::mutex> lk(g_m);
      g_used = useOvpn ? "openvpn" : "l2tp";
    }
    Trace(std::string("try ") + r.ip + (useOvpn ? " ovpn" : " l2tp"));
    const bool ok = useOvpn ? ovpn::Up(r, errKey, deadline) : tunnel::Up(r, errKey, deadline);
    Trace(std::string(ok ? " up " : " failed ") + r.ip + " err=" + errKey +
          " tail=" + (useOvpn ? ovpn::LastLog() : std::string("-")));
    if (ok) {
      up = true;
      usedHost = r.ip;
      break;
    }
  }
  if (g_cancel) {
    // Stop was pressed while this was dialling. Nothing is committed yet, so the
    // tunnel is closed and the machine is put back exactly as it was.
    tunnel::Down();
    std::string note;
    netguard::Repair(g_snap, note);
    SetState(State::Ready, "");
    g_busy = false;
    return;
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
  // and a real HTTPS request answers through it. Bounded by the clock, not by a
  // count of tries: a resolver pointed at a dead tunnel used to make each try
  // cost seconds and the loop run for minutes.
  SetStage(Stage::Verifying, usedHost);
  bool ok = false;
  const unsigned long long verifyUntil =
      (std::min)(deadline, GetTickCount64() + 20000ULL);
  while (GetTickCount64() < verifyUntil) {
    if (g_cancel) break;
    if (netguard::InternetOk() && !netguard::PublicIp().empty()) {
      ok = true;
      break;
    }
    Sleep(1000);
  }
  if (ok && g_cancel) ok = false;
  if (!ok) {
    tunnel::Down();
    std::string note;
    const bool back = netguard::Repair(g_snap, note);
    // A Stop pressed during the check is not a failure: the tab goes back to
    // Ready and nothing is reported as broken.
    if (g_cancel)
      SetState(State::Ready, "");
    else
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

std::string Mode() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_mode;
}

void SetMode(const std::string& mode) {
  const std::string want = (mode == "ovpn") ? "ovpn" : "l2tp";
  std::lock_guard<std::mutex> lk(g_m);
  g_mode = want;
}

bool OvpnAvailable() { return ovpn::Available(); }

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
  if (g_busy) {
    // A connect is in flight. Nothing is connected yet, so the tab goes back to
    // Ready now and the worker closes whatever it was dialling at its next
    // check. Before this, the button was disabled while connecting and there was
    // no way out of a dial that was never going to answer.
    SetState(State::Ready, "");
    return;
  }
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

Stage GetStage() {
  std::lock_guard<std::mutex> lk(g_m);
  if (g_state != State::Connecting) return Stage::Idle;
  // The tunnel knows whether it is still writing the entry or already dialling,
  // and that is the difference the user is waiting on.
  if (g_stage == Stage::SettingUp && tunnel::CurrentPhase() == tunnel::Phase::Dialing)
    return Stage::Dialing;
  return g_stage;
}

std::string StageRelay() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_stageRelay;
}

std::string StageTransport() { return tunnel::TransportName(); }

std::string LastTransport() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_used;
}

std::string DispatchTrace() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_trace;
}

std::string Detail() { return tunnel::LastAttempt(); }

std::string RelayHost() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_state == State::Connected ? g_relayHost : std::string();
}

}  // namespace vpn
