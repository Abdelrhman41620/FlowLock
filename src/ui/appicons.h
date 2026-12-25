#pragma once
#include <string>

// Logical size of an app's own icon in a row, at 100% scale. One size for every
// row, so the icons stand in a column and the names start at the same x.
extern int g_appIconPx;

// The app's own icon, ready to draw, or nullptr when it cannot be extracted.
// `path` is the exe's full image path when the engine knows it, which is the
// only reliable way to read the icon of a process the window cannot open;
// `dev` is the D3D11 device the texture belongs to; `px` is the device-pixel
// size to rasterise. Called per row per frame, so the result is cached.
void* AppIconFor(const std::string& exeName, const std::string& path, void* dev, int px);

// Drops every cached icon and path. Called when the app list is rebuilt from
// nothing, so a replaced or updated exe is picked up without a restart.
void AppIconsForget();
