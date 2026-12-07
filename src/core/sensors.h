#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Read-only machine figures for the in-game overlay. Nothing here touches the
// game: no process injection, no Present hook, no kernel driver. Every value is
// something Windows reports to any ordinary program, which is the whole point -
// documented Windows telemetry only. Whether Vanguard accepts it is untested.
namespace sensors {

struct Snapshot {
  double cpuPct = -1;      // whole-machine CPU load, -1 when not measured yet
  double ramPct = -1;      // committed physical memory, -1 when unavailable
  double ramUsedMb = -1;
  double ramTotalMb = -1;
  double gameRamMb = -1;   // working set of the game process, -1 when unknown
  double cpuTempC = -1;    // ACPI thermal zone, -1 when the firmware does not expose one
  double gpuPct = -1;      // busiest GPU engine from the Windows GPU performance counters, -1 when not reported
  double fps = -1;         // measured presents per second, -1 when nothing is presenting
  const char* fpsSource = "";  // "etw" when measured, "" when not
};

// Stops the background thread that reads temperature and GPU load.
void StopSensors();

// Cheap: call once a second from the UI thread.
Snapshot Read(uint32_t gamePid);

// Starts the frame-timing consumer (ETW on the DXGI provider, the same source
// PresentMon reads). Read-only: it opens a trace session and counts the presents
// the display stack already reports. Returns false when the session could not be
// opened, in which case fps stays -1 and the overlay says so instead of guessing.
// Which processes put frames on the screen at >= minFps over the last sample.
// This is what lets game detection work for games nobody wrote down: a game is
// a process that presents frames, which is true of Battlefield, Call of Duty and
// every other title, and false of a chat window sitting in the background.
std::vector<uint32_t> PresentingPids(double minFps);

bool StartFrameTiming();
void StopFrameTiming();
void SetFrameTimingPid(uint32_t pid);

// Diagnosis for the frame counter, used by --fpsprobe: which provider events
// actually arrive, with their names, levels and keywords. Collection is off
// unless SetFrameTimingDebug(true), so a normal run pays nothing for it.
void SetFrameTimingDebug(bool on);
std::string FrameTimingReport();
long long PresentEvents();  // frames matched as reaching the screen, any process

}  // namespace sensors
