#include "core/linenet.h"

#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>

namespace linenet {
namespace {
double g_bps = -1;
ULONGLONG g_prevTicks = 0;
ULONGLONG g_prevBytes = 0;
}  // namespace

double DownBps() {
  const ULONGLONG now = GetTickCount64();
  PMIB_IF_TABLE2 t = nullptr;
  if (GetIfTable2(&t) != NO_ERROR || !t) {
    g_bps = -1;
    return g_bps;
  }
  ULONGLONG hw = 0, any = 0;
  bool haveHw = false;
  for (ULONG i = 0; i < t->NumEntries; ++i) {
    const MIB_IF_ROW2& r = t->Table[i];
    if (r.Type == IF_TYPE_SOFTWARE_LOOPBACK || r.Type == IF_TYPE_TUNNEL) continue;
    if (r.OperStatus != IfOperStatusUp || r.MediaConnectState != MediaConnectStateConnected) continue;
    any += r.InOctets;
    // Hardware interfaces only, so a VPN's virtual adapter does not count the
    // same bytes twice.
    if (r.InterfaceAndOperStatusFlags.HardwareInterface) {
      hw += r.InOctets;
      haveHw = true;
    }
  }
  FreeMibTable(t);
  const ULONGLONG bytes = haveHw ? hw : any;
  if (g_prevTicks != 0 && now > g_prevTicks && bytes >= g_prevBytes) {
    g_bps = (double)(bytes - g_prevBytes) * 1000.0 / (double)(now - g_prevTicks);
  }
  g_prevTicks = now;
  g_prevBytes = bytes;
  return g_bps;
}

}  // namespace linenet
