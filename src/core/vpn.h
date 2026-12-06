#pragma once
#include <string>
#include <vector>

// The VPN tab's engine side: a WireGuard tunnel the user switches on and off.
//
// Design rule that matters more than anything here: starting the tunnel must
// never leave the machine without internet. So the tunnel is brought up and
// watched, and if it does not carry traffic it is taken straight back down,
// which restores the normal route. There is no kill switch: FlowLock never
// blocks traffic outside the tunnel, so a dead tunnel always falls back to the
// ordinary connection.
namespace vpn {

enum class State { NoProvider = 0, Ready = 1, Connecting = 2, Connected = 3, Error = 4 };

struct Location {
  const char* id;
  const char* labelKey;  // i18n key for the display name
};

// Exits offered in the picker. India is the only one the plan needs so far;
// another exit is one line here plus its own .conf.
const std::vector<Location>& Locations();

// Where the .conf for a location belongs: %APPDATA%\FlowLock\vpn\<id>.conf.
// The user's provider gives him this file; FlowLock only reads it.
std::wstring ConfPathFor(const std::string& locationId);

// The .conf path as text for the interface to show.
std::string ConfPathText(const std::string& locationId);

// Creates the VPN folder if needed and opens it in Explorer, so the user can
// drop the .conf his provider gives him.
void OpenConfFolder(const std::string& locationId);

// True when a usable .conf and a WireGuard install both exist. This is what
// makes Start pressable.
bool Configured();

// Why Start is off, as an i18n key ("" when nothing is wrong). Keys:
// vpn_e_noconf, vpn_e_nowg.
const char* ProblemKey();

// Starts the tunnel. Runs on a worker thread; the interface polls GetState().
// Returns false only when it could not even begin.
bool Start(const std::string& locationId);
void Stop();

State GetState();
// i18n key explaining a failure ("" when there is none): vpn_e_tunnel,
// vpn_e_route, vpn_e_install.
const char* ErrorKey();

std::string LocationId();
void SelectLocation(const std::string& id);

}  // namespace vpn
