#pragma once
#include <string>

#include "nlohmann/json.hpp"

class Backend;

// The whole picture, as JSON with exactly the field names in
// ui-web/src/data/mockSnapshot.ts. Not on the feed yet: step one of the binding
// pushes the live frame below, and this is what the rest of the tabs get once
// one tab has proven the bridge.
std::string BuildSnapshotJson(Backend& backend);

// The one read-only frame the feed carries in step one: the Apps numbers (name,
// down, up, priority), ping, loss and jitter, and whether the engine is there.
// Field names match ui-web/src/data/liveFrame.ts.
std::string BuildLiveFrameJson(Backend& backend);

// The settings the page shows and the switches it drives, read from the config
// the engine enforces: per-program limits and priorities, quotas with what the
// tracker has counted, Save Mode, Ping Guard, Panic Mute and the OSD. Field
// names match ui-web/src/data/liveFrame.ts. The page shows this and never a
// value it assumed, so a switch that the engine did not take never looks taken.
nlohmann::json SettingsJson(Backend& backend);
