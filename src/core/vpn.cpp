#include "core/vpn.h"
#include <mutex>

namespace vpn {
namespace {
std::mutex g_m;
State g_state = State::NoProvider;
std::string g_loc = "india";

// The exits the interface offers. Labels live in i18n so both languages read
// the same picker.
const std::vector<Location> kLocations = {{"india", "vpn_india"}};
}  // namespace

const std::vector<Location>& Locations() { return kLocations; }

bool Configured() {
  // No provider is wired in yet. Returning true here is what turns the tab
  // live: it must only happen once an account and a tunnel config exist on
  // this PC, because Start() would otherwise claim a connection that is not
  // there.
  return false;
}

bool Start(const std::string& locationId, std::string& err) {
  if (!Configured()) {
    err = "no VPN provider configured yet";
    return false;
  }
  std::lock_guard<std::mutex> lk(g_m);
  g_loc = locationId;
  g_state = State::Connecting;
  return true;
}

void Stop() {
  std::lock_guard<std::mutex> lk(g_m);
  if (g_state != State::NoProvider) g_state = State::Ready;
}

State GetState() {
  if (!Configured()) return State::NoProvider;
  std::lock_guard<std::mutex> lk(g_m);
  return g_state;
}

std::string LocationId() {
  std::lock_guard<std::mutex> lk(g_m);
  return g_loc;
}

void SelectLocation(const std::string& id) {
  std::lock_guard<std::mutex> lk(g_m);
  g_loc = id;
}

}  // namespace vpn
