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

// What a connect is doing right now. The tab used to show one word for the whole
// attempt, which on a blocked line was a minute of nothing; these are the steps
// it can name instead.
enum class Stage { Idle = 0, Picking = 1, SettingUp = 2, Dialing = 3, Verifying = 4 };
Stage GetStage();
// The relay the current stage is about ("" when there is none).
std::string StageRelay();
// "l2tp" or "sstp": the transport the current attempt is using.
std::string StageTransport();
// The transport the last attempt actually used ("l2tp" or "openvpn"), or "" when
// nothing has been attempted. Unlike StageTransport this does not go blank when
// the attempt ends, so a test can assert on it after the fact.
std::string LastTransport();
// The technical reason for the last failure, straight from the tunnel: relay,
// transport, the setup output, the RAS code and Windows' text for it. Empty when
// nothing has failed.
std::string Detail();

// Which transport a connect uses. "l2tp" is Windows' own dialler, which is
// what every earlier build used; "ovpn" is the bundled OpenVPN client over TCP
// 443, for lines that block L2TP. The choice is the user's and is remembered.
std::string Mode();
void SetMode(const std::string& mode);
bool OvpnAvailable();
// What the engine decided and what each attempt returned, as plain text: the
// connect test prints it so a failure can never be silent again.
std::string DispatchTrace();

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
