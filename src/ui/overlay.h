#pragma once
#include <windows.h>
#include "config.h"
#include "core/engine.h"

// The on-screen game-mode button. It appears the moment a game from the list is
// running, sits above the game, and does nothing to the network by itself.
// Only a press on it enters game mode. Drawn with GDI (no GPU objects), so it is
// cheap enough to keep alive while a game runs.
void OverlayTick(HINSTANCE inst, Config& cfg, Engine& eng);
void OverlayShutdown();
bool OverlayVisible();
RECT OverlayRect();
