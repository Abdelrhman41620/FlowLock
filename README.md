# FlowLock

Free, open-source (MIT) Windows network manager for gamers. Per-app live speeds, speed
limits and one-click block; a game-mode button that appears the moment a game starts and
narrows the connection to the game and Discord; Smart Ping Guard; a floating speed pill;
Arabic and English; seven eye-friendly themes; and a normal Setup.exe installer.

Windows 10/11 x64. Needs Administrator. The full engine runs on the WinDivert driver
(the WinDivert driver file carries a valid digital signature; FlowLock's own exe is not
code-signed, so Windows may warn the first time it runs). Light mode uses no driver at all.

## Game mode: detection never touches the network

1. You open a game from the list (Valorant, CS2, Dota 2, Apex, Fortnite, Deadlock, and more).
2. FlowLock notices, from the running process, the window in front and the game's title,
   and puts a game-mode button on screen above the game.
3. **Nothing changes yet.** Every app keeps its normal connection.
4. You press the button (or Ctrl+Alt+G). Now only the game, Discord and anything you added
   to the allowed list keep the network. Everything else is cut off, or slowed to the
   background limit if you prefer that mode.
5. The game exits and game mode ends by itself. The button is also in the app's Game tab.

The allowed list is edited inside the app, with a picker for running apps or by exe name.
If a game runs true exclusive fullscreen it can cover the button; the hotkey does the same
job from anywhere.

## Other features
- Per-app download/upload speed, limits in KB/s, one-click block (WinDivert, flow + network layers).
- Smart Ping Guard: watches ping, slows background apps while it rises above its normal level.
- Panic Mute on Ctrl+Alt+M.
- Floating click-through speed pill (OSD).
- Tray mode: closing the window frees the whole interface (window, GPU objects, fonts).
- Themes: Eye Comfort (default), Pure Light, Pitch Black, Slate Gray, Nebula Rainbow, Aqua Mint, Midnight Cyber.
- Arabic and English, switch instantly. Config in `%APPDATA%\FlowLock\config.json`.
- `%APPDATA%\FlowLock\status.json` holds what the app currently thinks (detected game,
  game mode, blocked apps, ping), refreshed every second; it is there for support and tests.
- Setup.exe installer (Inno Setup, English and Arabic) with Start Menu entry, optional
  desktop icon and optional start with Windows. Uninstall also removes `%APPDATA%\FlowLock`
  and any firewall rules or QoS policies the app created.
- Connection Doctor: a 45-second ping test that shows where packets are lost (your PC,
  Wi-Fi or cable, router, provider line), with a plain-words verdict, in Arabic and
  English. It runs without the driver.
- Light mode: no driver at all. Per-app blocking with ordinary Windows Firewall rules,
  upload limits with Windows QoS policies. In this mode there are no download limits and
  no speed measurement.

## How the shaping works, and its limits
See [docs/SHAPING.md](docs/SHAPING.md). Short version: a signed driver is the only way to
shape traffic like NetLimiter does, and we cannot ship our own signed driver, so FlowLock
uses WinDivert (whose driver file is digitally signed) and shapes TCP/UDP per process in user mode.
No priority marking, ICMP untouched, download limits work by dropping and delaying packets,
and anti-cheat software may object to any packet driver. Light mode avoids the driver
entirely, with the trade-offs listed in the docs.

## Build
1. Install Visual Studio Build Tools with "Desktop development with C++" and CMake.
2. In an "x64 Native Tools Command Prompt":
   ```
   powershell -ExecutionPolicy Bypass -File scripts\fetch_deps.ps1
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```
3. Run `build\FlowLock.exe` (it asks for Administrator). `WinDivert.dll` and `WinDivert64.sys` are copied next to it.

Installer: `ISCC.exe installer\FlowLock.iss` after `dist\FlowLock` exists.

GitHub Actions (`.github/workflows/build.yml`) builds the app, the installer, runs a
wording guard (banned safety claims), a signature check, the Connection Doctor self-test,
a Light mode test on real firewall rules and QoS policies, a screenshot tour, a silent
install/uninstall test, a game-mode test (detection, the button, the cut) and a
real-traffic throttle test, and uploads the artifacts.
