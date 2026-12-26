# Screenshot harness (Linux)

Builds the real interface code against stand-ins for Win32/D3D and the engine,
draws it with the real ImGui, and rasterises ImGui's draw lists to a PNG. It is
how the interface gets looked at while iterating; the shipped build and its
screenshots come from CI on Windows.

    g++ -std=c++20 -O2 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -o /tmp/shot \
      harness/shot.cpp harness/raster.cpp harness/fakes.cpp harness/app_ui_tu.cpp \
      src/ui/appicons.cpp src/ui/theme.cpp src/ui/i18n.cpp src/ui/arabic.cpp src/ui/flags.cpp \
      third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp \
      third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp \
      -I src -I /tmp/gen -I third_party/imgui -I third_party/imgui/backends \
      -DFLOWLOCK_NO_WINICONS -I harness/stub -I harness

    /tmp/shot --tab 0 --theme 0 --lang 1 --scale 2 --frames 90 --out /tmp/apps-dark.png

`/tmp/gen/flowlock_build.h` is the header CMake normally generates:

    printf '#pragma once\n#define FLOWLOCK_BUILD "harness"\n' > /tmp/gen/flowlock_build.h

Tabs: 0 apps, 1 game, 2 ping, 3 doctor, 4 voicefix, 5 vpn, 6 settings, 7 features,
8 about, 9 limits (--limits 0 priorities, 1 quotas, 2 filters, 3 Save Mode), 10 history,
11 speed test. Themes: 0 Glass Dark, 1 Glass Light.
