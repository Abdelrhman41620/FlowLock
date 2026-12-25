#pragma once
#include <string>

// Logical size of an app's own icon in a row, at 100% scale. One size for every
// row, so the icons stand in a column and the names start at the same x.
extern int g_appIconPx;

// The app's own icon, ready to draw, or nullptr when it cannot be extracted.
// `dev` is the D3D11 device the texture belongs to; `px` is the device-pixel
// size to rasterise. Called per row per frame, so the result is cached.
void* AppIconFor(const std::string& exeName, void* dev, int px);

// A stand-in for the review harness only: a stable colour per exe name, so a
// screenshot shows recognisable tiles before the Windows build supplies the
// real ones. Always false in the shipped build, which draws the neutral mark
// instead rather than inventing a badge per app.
bool AppIconStandIn(const std::string& exeName, unsigned* rgb);

// Drops every cached icon and path. Called when the app list is rebuilt from
// nothing, so a replaced or updated exe is picked up without a restart.
void AppIconsForget();
