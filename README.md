# FlowLock

Free, open-source (MIT) Windows network manager for gamers. A light NetLimiter-style tool:
per-app live speeds, speed limits, one-click block, Auto Game Mode, Smart Ping Guard,
Panic Mute hotkey, a floating speed pill, Arabic and English, and seven eye-friendly themes.

Windows 10/11 x64 only. Needs Administrator (WinDivert driver).

## Features
- Per-app download/upload speed, limits (KB/s) and block, using WinDivert (flow + network layers).
- Auto Game Mode: when a game from your list runs, every other app drops to a background speed.
- Smart Ping Guard: watches ping, slows background apps while it rises above its normal level.
- Panic Mute: Ctrl+Alt+M blocks all non-game traffic, press again to restore.
- Floating click-through OSD pill with speeds and ping.
- Tray mode: closing the window frees the whole interface (window, GPU objects, fonts).
- Themes: Eye Comfort (default), Pure Light, Pitch Black, Slate Gray, Nebula Rainbow, Aqua Mint, Midnight Cyber.
- Arabic (RTL shaping built in) and English, switch instantly. Config in %APPDATA%\FlowLock\config.json.

## Build
1. Install Visual Studio Build Tools with "Desktop development with C++" and CMake.
2. In an "x64 Native Tools Command Prompt":
   ```
   powershell -ExecutionPolicy Bypass -File scripts\fetch_deps.ps1
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```
3. Run `build\FlowLock.exe` (it asks for Administrator). `WinDivert.dll` and `WinDivert64.sys` are copied next to it.

GitHub Actions (`.github/workflows/build.yml`) builds the same way and uploads a ready zip.

## Notes
- Limits shape TCP/UDP by delaying or dropping packets in user mode. Loopback and DNS are never touched.
- Anti-cheat software may dislike packet drivers. Use at your own risk with games that enforce it.
