#pragma once
#include <windows.h>
#include "config.h"
#include "core/engine.h"

// Small click-through always-on-top pill with live speeds and ping. Drawn with GDI,
// no GPU objects, so it costs almost nothing. Call once per second.
void OsdTick(HINSTANCE inst, Config& cfg, Engine& eng);
void OsdShutdown();
