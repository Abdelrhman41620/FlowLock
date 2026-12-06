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
// key explaining why ("" when it worked).
bool Up(const vpngate::Relay& relay, std::string& errKey);

// What the last setup attempt printed, for the log. Never contains a secret:
// the only credential is the published vpn/vpn pair.
std::string LastDetail();

// Hangs up. Safe to call when nothing is up.
void Down();

// True while Windows reports the connection up.
bool Alive();

}  // namespace tunnel
