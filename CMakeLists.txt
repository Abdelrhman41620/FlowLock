cmake_minimum_required(VERSION 3.20)
project(FlowLock VERSION 2.1.2 LANGUAGES CXX RC)

# Short commit hash, shown on the About screen so bug reports name the build.
# Passed as a generated header: command-line quoting of string defines is
# fragile across shells, this is not.
if(NOT FLOWLOCK_BUILD)
  set(FLOWLOCK_BUILD "dev")
endif()
string(SUBSTRING "${FLOWLOCK_BUILD}" 0 7 FLOWLOCK_BUILD)
file(WRITE "${CMAKE_BINARY_DIR}/flowlock_build.h" "#pragma once\n#define FLOWLOCK_BUILD \"${FLOWLOCK_BUILD}\"\n")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT MSVC)
  message(FATAL_ERROR "FlowLock needs MSVC (Visual Studio Build Tools, x64).")
endif()

# Third party files are downloaded by scripts/fetch_deps.ps1
set(WD_DIR    ${CMAKE_SOURCE_DIR}/third_party/WinDivert)
set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)
foreach(f "${WD_DIR}/include/windivert.h" "${WD_DIR}/x64/WinDivert.lib"
          "${IMGUI_DIR}/imgui.cpp" "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
          "${CMAKE_SOURCE_DIR}/third_party/nlohmann/json.hpp")
  if(NOT EXISTS "${f}")
    message(FATAL_ERROR "Missing ${f}. Run: powershell -ExecutionPolicy Bypass -File scripts/fetch_deps.ps1")
  endif()
endforeach()

add_library(imgui STATIC
  ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
  ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(imgui PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)

configure_file(${CMAKE_SOURCE_DIR}/cmake/version.rc.in ${CMAKE_BINARY_DIR}/version.rc @ONLY)
add_executable(FlowLock WIN32
  ${CMAKE_SOURCE_DIR}/app.rc
  ${CMAKE_BINARY_DIR}/version.rc
  src/main.cpp src/service.cpp src/backend.cpp src/config.cpp src/core/engine.cpp src/core/doctor.cpp src/core/light.cpp src/core/pingguard.cpp src/core/priority.cpp src/core/quota.cpp src/core/connlimit.cpp src/core/stats.cpp src/core/ipc.cpp src/core/linebw.cpp src/core/vpn.cpp src/core/relays.cpp src/core/vpngate.cpp src/core/netguard.cpp src/core/tunnel.cpp src/core/matchping.cpp src/core/linenet.cpp src/core/ovpn.cpp src/core/sensors.cpp src/core/update.cpp src/core/appupdate.cpp src/core/zipread.cpp src/ui/flags.cpp src/ui/arabic.cpp
  src/ui/i18n.cpp src/ui/theme.cpp src/ui/app_ui.cpp src/ui/osd.cpp src/ui/overlay.cpp src/ui/voicefix.cpp src/ui/appicons.cpp)

target_include_directories(FlowLock PRIVATE src ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/third_party ${WD_DIR}/include)
target_compile_definitions(FlowLock PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  _WIN32_WINNT=0x0A00 WINVER=0x0A00 _CRT_SECURE_NO_WARNINGS)
target_compile_options(FlowLock PRIVATE /W3 /permissive- /utf-8 /EHsc
  $<$<CONFIG:Release>:/O2 /GL /Gy /Gw>)
target_link_options(FlowLock PRIVATE
  "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'"
  $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /MAP:FlowLock.map>)
target_link_libraries(FlowLock PRIVATE advapi32 imgui ${WD_DIR}/x64/WinDivert.lib
  d3d11 dxgi dwmapi iphlpapi ws2_32 shell32 user32 gdi32 ole32 oleaut32 advapi32 shlwapi winmm winhttp bcrypt)

add_custom_command(TARGET FlowLock POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${WD_DIR}/x64/WinDivert.dll ${WD_DIR}/x64/WinDivert64.sys $<TARGET_FILE_DIR:FlowLock>)

# The design's faces (Inter and Noto Sans Arabic) are copied beside the exe
# so the interface is set in the same type as the design on any machine.
add_custom_command(TARGET FlowLock POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/assets/fonts $<TARGET_FILE_DIR:FlowLock>/assets/fonts)

# --- The web UI (opt-in) -----------------------------------------------------
# Off by default: the ImGui window is the shipped interface, and a build that
# does not ask for the web UI is byte-for-byte the build it was before this
# option existed.
# The window is the page now, so this is on unless a build says otherwise.
option(FLOWLOCK_WEB_UI "Build the WebView2 host that shows ui-web" ON)
if(FLOWLOCK_WEB_UI)
  set(WV2_DIR ${CMAKE_SOURCE_DIR}/third_party/WebView2)
  if(NOT EXISTS "${WV2_DIR}/build/native/include/WebView2.h")
    message(FATAL_ERROR "Missing ${WV2_DIR}. Run: powershell -ExecutionPolicy Bypass -File scripts/fetch_deps.ps1")
  endif()
  target_sources(FlowLock PRIVATE
    src/core/wsproto.cpp src/core/websocket.cpp src/core/snapshotjson.cpp
    src/webui/host.cpp src/webui/appicon_png.cpp)
  target_compile_definitions(FlowLock PRIVATE FLOWLOCK_WEB_UI=1)
  # The page's own debugger, for the test that drives a real click. Off by
  # default and compiled out of every build that does not ask for it: a release
  # binary contains no code that can open a debug port, whatever is set on the
  # machine it runs on.
  option(FLOWLOCK_WEBUI_DEBUGGER "Build the web host with the page's debug port open (tests only)" OFF)
  if(FLOWLOCK_WEBUI_DEBUGGER)
    target_compile_definitions(FlowLock PRIVATE FLOWLOCK_WEBUI_DEBUGGER=1)
  endif()
  target_include_directories(FlowLock PRIVATE ${WV2_DIR}/build/native/include)
  # Static loader: no WebView2Loader.dll to ship beside the exe.
  # windowscodecs: the app icons the host reads from each exe are encoded to PNG
  # here, so the page gets an image instead of a texture handle.
  # comdlg32: the Add app button opens the Windows program picker in the host.
  target_link_libraries(FlowLock PRIVATE ${WV2_DIR}/build/native/x64/WebView2LoaderStatic.lib
    windowscodecs comdlg32)

  # The page is part of the build, not a step somebody has to remember: if it has
  # not been built, it is built here, so the release path needs no npm step of its
  # own and a package can never be made without it.
  if(NOT EXISTS "${CMAKE_SOURCE_DIR}/ui-web/dist/index.html")
    find_program(FLOWLOCK_NPM NAMES npm npm.cmd)
    if(NOT FLOWLOCK_NPM)
      message(FATAL_ERROR "ui-web/dist is missing and npm was not found; the window cannot be packaged")
    endif()
    add_custom_command(TARGET FlowLock PRE_BUILD
      COMMAND ${FLOWLOCK_NPM} ci
      COMMAND ${FLOWLOCK_NPM} run build
      WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/ui-web"
      COMMENT "Building the page")
  endif()

  # The built page travels next to the exe; the host loads it with relative paths.
  # The last command checks it landed, so a build whose page is missing fails
  # here, loudly, instead of shipping a package that opens the built-in window.
  add_custom_command(TARGET FlowLock POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/ui-web/dist" "$<TARGET_FILE_DIR:FlowLock>/ui-web"
    COMMAND ${CMAKE_COMMAND}
            -DPAGE=$<TARGET_FILE_DIR:FlowLock>/ui-web/index.html
            -P "${CMAKE_SOURCE_DIR}/cmake/require_page.cmake"
    COMMENT "Copying the built web UI next to the exe")

  # The wire format is pure code, so CI proves it without a window or admin.
  add_executable(wsproto_selftest tests/wsproto_main.cpp src/core/wsproto.cpp)
  target_include_directories(wsproto_selftest PRIVATE src)
  set_target_properties(wsproto_selftest PROPERTIES CXX_STANDARD 20)
endif()
