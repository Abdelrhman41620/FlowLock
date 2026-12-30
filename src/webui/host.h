#pragma once

// HINSTANCE lives here. This header is included before anything else in
// host.cpp, so windows.h has to come in with it.
#include <windows.h>

#include <string>

class Backend;

// The web UI in its own window.
//
// Starts the feed, hosts ui-web/dist in WebView2 and runs until the window
// closes. Returns 0 on a clean close; `err` says why otherwise. Nothing here
// touches the driver, the ping path or packet loss: it only reads snapshots.
int RunWebUiWindow(HINSTANCE instance, Backend& backend, const std::wstring& distDir, std::string* err);
