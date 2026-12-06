#pragma once
#include <string>
#include <vector>

// The VPN tab's engine side.
//
// Today FlowLock has no VPN provider wired in: nothing here connects anywhere,
// Configured() is false, and the tab says so plainly instead of pretending.
// When a provider and an account are chosen, Start() is the single place that
// gains a real tunnel; the interface already talks to it in these terms.
namespace vpn {

enum class State { NoProvider = 0, Ready = 1, Connecting = 2, Connected = 3, Error = 4 };

struct Location {
  const char* id;
  const char* labelKey;  // i18n key for the display name
};

// Exits offered in the picker. India is the only one the plan needs so far;
// another exit is one line here.
const std::vector<Location>& Locations();

// True when an account and a tunnel config for the chosen provider exist on
// this PC. This is the switch that turns the tab live.
bool Configured();

// Starts the connection to one location. Returns false and fills err while no
// provider is configured, so the interface can explain rather than fake it.
bool Start(const std::string& locationId, std::string& err);
void Stop();

State GetState();
std::string LocationId();
void SelectLocation(const std::string& id);

}  // namespace vpn
