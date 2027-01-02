#pragma once

// HINSTANCE lives here. This header is included before anything else in
// host.cpp, so windows.h has to come in with it.
#include <windows.h>

#include <functional>
#include <string>

class Backend;

// The web UI as a surface on the app's own runtime.
//
// StartWebUi creates the window, the feed and the command thread and returns:
// it does NOT run a message loop of its own, so the app's loop keeps driving
// the tray, the timers, the hotkeys, the OSD, the overlay, the single-instance
// guard, the update settle and the config save exactly as it does for the
// built-in window. The window is what a person sees; the runtime underneath it
// is the same one in both builds.
//
// `startEngine` is the one lifecycle action the page may ask for: start the
// engine the way this launch would have. It returns true only when the engine
// really started, and fills `err` with the engine's own reason when it did not.
// Returns false with `err` set when the window could not open at all, which is
// what makes the caller fall back to the built-in window.
bool StartWebUi(HINSTANCE instance, Backend& backend, const std::wstring& distDir,
                std::function<bool(std::string&)> startEngine, std::string* err);

// True once StartWebUi has succeeded, so the tray and the menu know which
// surface to bring back.
bool WebUiStarted();

// Bring the window back, and put it away without ending the app: the tray is
// what a closed or minimised window goes back to, in both builds.
void ShowWebUi();
void HideWebUi();

// Writes one line to the same log the window keeps, from anywhere in the app
// (the app's own exit paths included), so a process that ends without saying
// why is never the only evidence of what happened.
void WebUiLog(const std::string& what);

// True when the window opened but its page never drew anything: the caller
// then closes this surface and shows the built-in window, so a page that cannot
// run is a fallback rather than a dead app. Sticky for the life of the process.
bool WebUiPageFailed();

// The page's own command path, without a page: one JSON message in, the host's
// answer out. Used by --webui-settings-selftest so the switches are proven
// against the engine in a run, and not only compiled.
std::string RunCommandJson(Backend& backend, const std::string& message);

// Stops the page, the command thread and the feed, and destroys the window.
// Called once, on the way out.
void StopWebUi();
