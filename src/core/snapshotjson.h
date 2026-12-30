#pragma once
#include <string>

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
