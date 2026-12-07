#pragma once

// The machine's own throughput, from the counters Windows keeps for each
// interface - the same numbers Task Manager shows.
//
// The engine's packet counters only see traffic that was attributed to a
// process, which is why the strip could read 0 KB/s in the middle of a match,
// and in light mode there is no packet capture at all. These counters are live
// in both modes.
namespace linenet {

// Bytes per second coming in, summed over the machine's hardware interfaces.
// -1 means there is no reading, and the caller shows a dash rather than a zero.
double DownBps();

}  // namespace linenet
