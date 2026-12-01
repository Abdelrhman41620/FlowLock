#pragma once
#include <map>
#include <set>
#include <string>

// Light mode: no kernel driver at all.
//
// Blocking is done with Windows Firewall rules (the same WFP rules you can see
// in Windows Defender Firewall, grouped under "FlowLock"), and upload limits
// with Windows QoS policies. It is weaker than the driver on purpose:
//   - a limit here covers upload only, never download;
//   - a block covers a whole program, not one connection;
//   - no byte counters, so no speed readout.
// Everything it creates is named with the FlowLock prefix, so it can be found
// and removed again (on exit, on start, and by the uninstaller).
class LightRules {
 public:
  // COM must be ready on the calling thread; open() sets it up for this thread.
  bool open(std::string& err);
  void close();

  // Removes every rule and policy this app ever created. Returns how many went.
  int purgeAll();

  // Replaces the current set with exactly `paths` (full exe paths, lowercase).
  // Returns the number of rules now present.
  int setBlocked(const std::set<std::string>& paths, std::string& err);

  // Replaces the current set of upload limits: exe path -> bits per second.
  int setThrottled(const std::map<std::string, long long>& bits, std::string& err);

  // What Windows actually holds right now, counted from the firewall and from
  // the QoS store (not from our own bookkeeping). -1 = could not be read.
  int countRules();
  int countQos();

  const std::set<std::string>& blocked() const { return blocked_; }
  const std::map<std::string, long long>& throttled() const { return throttled_; }
  const std::string& lastError() const { return err_; }

 private:
  bool addBlock(const std::string& path, std::string& err);
  bool removeBlock(const std::string& path, std::string& err);
  bool applyQos(const std::string& path, long long bits, std::string& err);
  bool dropQos(const std::string& path, std::string& err);
  void* policy_ = nullptr;  // INetFwPolicy2*
  void* rules_ = nullptr;   // INetFwRules*
  bool com_ = false;
  std::set<std::string> blocked_;
  std::map<std::string, long long> throttled_;
  std::string err_;
};
