#pragma once
#include <string>

#include "core/vpngate.h"

// The second transport: OpenVPN over TCP 443.
//
// L2TP needs the line to allow IPsec and UDP 500/4500; a line that blocks them
// blocks every relay no matter which country is picked. TCP 443 looks like an
// ordinary HTTPS session to the network, which is the whole point of this mode.
//
// The client and its driver ship with FlowLock (installer\openvpn), so there is
// nothing to download and nothing for the user to install. The relay's own
// published config is written out at connect time with proto tcp and port 443,
// and the client is started by the same elevated service that dials L2TP.
namespace ovpn {

// True when the bundled client is where the installer puts it.
bool Available();
// Checks a relay's published configuration before any of it is used. Only
// directives this mode can safely carry are accepted, and the ones that can make
// the client run a program are refused by name. False means "do not connect",
// and why names what was refused.
bool FilterConfig(const std::string& raw, std::string& out, std::string& why);

// The same relay over TCP 443. errKey is an i18n key when it fails ("" when it
// worked). Everything has to fit inside deadlineMs, including the handshake.
bool Up(const vpngate::Relay& relay, std::string& errKey, unsigned long long deadlineMs);

// True while the client we started is still running.
bool Alive();

// Asks the client to shut down and waits for it, so its routes go away with it.
// Safe to call when nothing is running.
void Down();

// The tail of the client's own log: this is the line a failure is reported with.
std::string LastLog();

// Where the bundled client lives, for the installer's and CI's checks.
std::string ExePath();

}  // namespace ovpn
