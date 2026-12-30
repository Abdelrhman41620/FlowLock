#pragma once

// HINSTANCE lives here. This header is included before anything else in
// host.cpp, so windows.h has to come in with it.
#include <windows.h>

#include <functional>
#include <string>

class Backend;

// The web UI in its own window.
//
// Starts the feed, hosts ui-web/dist in WebView2 and runs until the window
// closes. Returns 0 on a clean close; `err` says why otherwise. Nothing here
// touches the driver, the ping path or packet loss: it only reads snapshots.
// `startEngine` is the one lifecycle action the page may ask for: start the
// engine the way this launch would have. It returns true only when the engine
// really started, and fills `err` with the engine's own reason when it did not.
int RunWebUiWindow(HINSTANCE instance, Backend& backend, const std::wstring& distDir,
                   std::function<bool(std::string&)> startEngine, std::string* err);
