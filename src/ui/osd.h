#pragma once
#include <windows.h>
#include <string>
#include "config.h"
#include "backend.h"

// Small click-through always-on-top pill with live speeds and ping. Drawn with GDI,
// no GPU objects, so it costs almost nothing. Call once per second.
void OsdTick(HINSTANCE inst, Config& cfg, Backend& eng);

// The strip's one decision: it belongs to the game that owns the window in front.
// Nothing detected, or a game that is running while something else is in front,
// keeps it off the screen. "forced" is the test switch that pins it up.
bool OsdGateShow(const std::string& det, bool inGame, bool inFront, bool forced, bool fgGame = false);
void OsdShutdown();
