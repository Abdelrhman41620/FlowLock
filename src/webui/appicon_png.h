#pragma once
#include <string>

// The app's own icon, ready for an <img>: a `data:image/png;base64,...` URL, or
// an empty string when it cannot be read. The path is the exe's full image path
// as the engine reports it, so the artwork comes from the file itself and never
// from a name match or the shell's generic application icon. Called once a
// second per app, so the result is cached by path; a miss is retried now and
// then, because an exe that was locked can become readable later.
std::string AppIconDataUrl(const std::string& path, int px);

// One frame's worth of extraction budget. Reading several exes at once is a
// visible stall on the window thread, so the icons fill in over the first few
// frames instead of all at once.
void AppIconsFrameTick();
