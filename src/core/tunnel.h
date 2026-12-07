#pragma once
#include <string>

#include "core/vpngate.h"

// The transport: how the machine actually gets onto a relay.
//
// The cheap path is Windows' own VPN client through RAS, which means no bundled
// binary and nothing new in the installer. If a machine cannot use it, another
// backend can be added behind these four calls without the tab noticing.
namespace tunnel {

// Name of the connection as it appears in Windows' VPN list.
const wchar_t* EntryName();

// Creates or repoints the entry at this relay and dials it. False with an i18n
// key explaining why ("" when it worked). deadlineMs is a GetTickCount64()
// moment the whole attempt has to fit inside: the setup call and the dial are
// both cut short rather than left to Windows' own idea of a timeout.
bool Up(const vpngate::Relay& relay, std::string& errKey, unsigned long long deadlineMs);

// The same relay through SSTP on TCP 443, with the same vpn/vpn login. Used
// after L2TP fails everywhere: a line that filters L2TP or IPsec usually lets
// SSTP through, because to the network it looks like an ordinary HTTPS session.
bool UpSstp(const vpngate::Relay& relay, std::string& errKey, unsigned long long deadlineMs);

// How far the current attempt has got, so the tab can say "dialling" instead of
// one word for the whole minute.
enum class Phase { Idle = 0, SettingUp = 1, Dialing = 2 };
Phase CurrentPhase();
// "l2tp" or "sstp": which transport the current attempt is using.
const char* TransportName();

// The most recent attempt only: relay, transport, the setup output, the RAS code
// and Windows' own text for it. This is what the tab shows when a connect fails.
std::string LastAttempt();

// What the last setup attempt printed, for the log. Never contains a secret:
// the only credential is the published vpn/vpn pair.
std::string LastDetail();

// Hangs up. Safe to call when nothing is up.
void Down();

// True while Windows reports the connection up.
bool Alive();

}  // namespace tunnel
