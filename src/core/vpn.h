#pragma once
#include <string>

// The VPN tab's engine: pick a relay in the chosen country, take a snapshot of
// the network, bring the tunnel up, prove it carries traffic, and put everything
// back when it stops.
//
// The rule that matters most: starting the VPN must never leave the machine
// without internet. So nothing is committed until the tunnel actually answers,
// and a tunnel that drops or fails is closed and the routes and DNS are repaired
// from the snapshot. There is no kill switch.
namespace vpn {

enum class State { NoProvider = 0, Ready = 1, Connecting = 2, Connected = 3, Error = 4 };

std::string LocationId();  // the chosen country code
void SelectLocation(const std::string& code);

// True when the list is loaded and the chosen country has a relay.
bool Configured();
// Why Start is off, as an i18n key ("" when nothing is wrong).
const char* ProblemKey();

bool Start(const std::string& code);
void Stop();
State GetState();
// i18n key explaining a failure ("" when there is none).
const char* ErrorKey();
// The address of the relay the live tunnel goes through: the published IP,
// which is what the dial used. The published host label is a bare name
// ("public-vpn-136") and means nothing to him on its own, so it is not shown.
// Empty unless a tunnel is up.
std::string RelayHost();
// Stops the watchdog and joins the workers. Used before a test process exits.
void Shutdown();

}  // namespace vpn
