#pragma once
// Connection Doctor: measures loss, ping and jitter with plain ICMP pings (no driver, no
// admin-only API) and says where the problem most likely is: Wi-Fi, router, the line to
// the provider, or nothing. It cannot fix those; it tells the user which one it is.
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct DoctorTarget {
  std::string label, addr;
  int sent = 0, lost = 0;
  double avg = 0, jitter = 0, maxMs = 0;
  double lossPct() const { return sent ? 100.0 * lost / sent : 0.0; }
};

enum class Verdict {
  None,         // not run yet
  TooShort,     // not enough samples to judge
  NoReplies,    // internet targets do not answer ping at all
  LocalWifi,    // loss already between this PC and the router, on Wi-Fi
  LocalWired,   // loss already between this PC and the router, on a cable
  RouterOrIsp,  // router answers clean, both internet targets lose packets
  OneRoute,     // only one internet target loses packets
  Spikes,       // no loss but unstable ping
  Healthy,      // no loss, steady ping
};

struct DoctorInput {
  bool haveGateway = false;
  bool wifi = false;
  DoctorTarget gw;
  DoctorTarget net[2];
};

// Pure function, unit-tested in CI (--selftest-doctor).
Verdict Judge(const DoctorInput& in);
const char* VerdictKey(Verdict v);  // i18n key prefix, e.g. "doc_v_wifi"

struct DoctorSnapshot {
  bool running = false, done = false, demo = false;
  float progress = 0;
  std::string adapter;  // friendly adapter name
  DoctorInput in;
  Verdict verdict = Verdict::None;
};

class Doctor {
 public:
  ~Doctor() { cancel(); }
  void start(int seconds);
  void cancel();
  DoctorSnapshot snapshot();
  bool running() const { return running_; }
  // Fixed made-up numbers for the CI screenshot of the verdict screens. The UI labels them.
  void demo(int scenario);

 private:
  void run(int seconds);
  std::atomic<bool> running_{false}, stop_{false}, done_{false};
  std::atomic<float> progress_{0};
  std::thread th_;
  std::mutex m_;
  std::string adapter_;
  bool haveGw_ = false, wifi_ = false, demo_ = false;
  DoctorTarget t_[3];
  std::vector<float> rtt_[3];
};

std::string DoctorJson(const DoctorSnapshot& s);
