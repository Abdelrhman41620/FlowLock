# Release notes

What each version changed, in the words the app shows under "Version x is
ready". The build reads the section for the version it is packaging and writes
it into `version.json` as `notes`, so the update card can say what is new
before anything is downloaded. One section per version, `## <version>`.

## 2.1.5

- The window no longer dies seconds after it opens. This program starts its engine when it launches, and the page asks it to start the engine on its first screen. The second start was being run as if it were a first one, and starting one engine twice ended the process. A start asked of an engine that is already running now answers yes, because it is running.
- The page no longer calls a running engine offline. The frame the page reads took the engine's connected state from the service pipe alone, and there is no pipe when this program is itself the engine, so the rail printed the engine's version and driver while every control that drives it stayed disabled. The frame now asks the same question the app's own window asks: is the engine running, and reachable when a service owns it.
- A failed test now fails in seconds and carries the app's own log with it, instead of retrying a process that died ten minutes earlier.
- Two real faults found by static analysis are gone: a handle that was closed twice in light mode, and a path taken from a string that had already been destroyed.
- The audit also fixed a wide-character string being cut down to one byte per character in the start-up log and in the overlay's program name, a backslash lost from a message the app shows, a gateway the app could not parse being written as a broadcast address, and every compiler warning the build was producing.
- Everything that was true of 2.1.4 is still true: a page that loads and never draws falls back to the window built into the same program, the switches write the settings the engine enforces, a control the engine did not take does not move, a page with no engine says so instead of filling the space, and Arabic mirrors the whole layout.

## 2.1.4

- The window can no longer be dead. If the page loads but never draws anything, FlowLock says so in its log, writes the reason beside its config, and opens the window that is built into the same program instead of leaving a window with nothing in it. The same fallback already covered a window that could not open at all; now it covers a page that opens and stays empty.
- The installed app no longer waits on the service for the window's own settings. The switches the page shows used to be read from the FlowLock service on the window's thread, once a second, so a service busy with real traffic could hold the window up with it. They are read on the thread that already polls the service, and the window draws what that thread last brought back.
- A switch that was just changed reads back as the value that was written, not the one from before the write: the copy the page reads is taken again right after the save.
- About names the interface's real build. It was a fixed literal that still said 2.1.2 inside 2.1.3; it now comes from the page's own package version, which the release bumps with the app.
- Everything that was true of 2.1.3 is still true: the switches write the settings the engine enforces, a control the engine did not take does not move, a page with no engine says so instead of filling the space, and Arabic mirrors the whole layout.

## 2.1.3

- The window drives the engine now. Save Mode with its two modes and its rate, priority shaping, the in-game overlay with its readings and its corner, Panic Mute, Ping Guard, a ceiling for any program, and quotas you can add, top up, reset and remove: every one of those is a switch that writes the same settings the app's own window writes, and every one of them shows the value the engine reports back rather than the value you asked for.
- A switch that the engine did not take does not move. The page asks, the engine answers, and the control is drawn from that answer, so nothing on screen can show a setting that is not set.
- A quota can be removed. The record the tracker kept for it goes with it, and the file the app saves no longer names a quota nobody has.
- Save Mode's switch reads correctly while it is on. The window used to say it was off a moment after you turned it on, because the switch was being read through the same rule that stops Save Mode coming back on by itself after a restart. The rule still holds for a restart; the window now shows the switch you actually pressed.
- Settings stops listing the engine's settings as read-only. The four things that belong to this window are still here, and the engine's own switches sit beside them.
- The overlay's live preview and the setup wizard stay in the app's own window, and there is a button beside the overlay controls that opens it. A page cannot draw a strip over your screen, and it does not pretend to.
- Everything that was true of 2.1.2 is still true: the numbers are the engine's, a page with no engine says so instead of filling the space, and Arabic mirrors the whole layout.

## 2.1.2

- This release is the window, rebuilt page by page, and every page in it acts. From the window you can start the engine, turn Game Mode on and off, add a program, block and unblock one, run a line test, run the Connection Doctor, read and export the history, fetch and verify TalkU's official installer, and pick a country and connect the VPN. Everything it shows is the engine's own report.
- Speed Test runs the engine's own download and upload measurement and shows the two numbers only after a run produced them. Connection Doctor runs the same three-target check the app's own window runs and gives one verdict. History reads the engine's daily record and its connection decisions, and exports both as CSV. Voice Fix fetches TalkU's official installer, checks it against the hash GitHub publishes, deletes it if it does not match, and only then offers to run it. VPN picks a country, connects, and says which step it is on.
- Every number on every page comes from the engine's own frame. Where the engine has not reported something, the page says which of three states it is in: the engine is not running, the engine is up and nothing has arrived yet, or the engine is up and there is nothing on the line right now. Nothing is filled in with a stand-in figure.
- Ping Guard no longer shows invented literals. Its readings and its chip are the engine's, and the page says that reading is all it does for now.
- The rail groups the five pages that measure or drive their own module under one heading, because they are the measuring half of the app rather than the core four.
- Settings says which settings belong to the engine. Language, palette and motion really do change this window; the engine's own settings are listed as the engine's and read-only here, rather than as switches that change nothing.
- About names the engine and the interface as two builds with their own numbers, keeps the third-party licences, and says where the app keeps its files.
- No control looks live when it cannot act: an action that needs the engine is dimmed while there is no engine, and says why.
- Arabic mirrors the whole layout, page by page, including numbers and units.
- A page with no engine no longer borrows the preview's sample data to look busy.
- The app checks for a new version when it starts, as it did before this release. The request is a plain
  GET of this app's own update file on this project's site: nothing about the machine, the install or the
  person is sent, and nothing is collected. It runs in the background and can never hold up the window.

## 2.0.4

- The update control has its own row in the rail, above Settings, with a small green dot that breathes when a newer version is waiting. It used to be the last card on the Settings page, below everything else, where you had to scroll to find it.
- Settings opens on the update card now, so the row and the card are in the same place and the card can never be the one that gets cut off at the bottom of the page.
- An update comes down as the app's own files, not the whole installer: about 1.6 MB instead of 5.3 MB. The app replaces itself and comes back on the new version on its own, and if the new build does not start, the previous one is put back.
- The update feed can be signed and published again. The step that signs it was looking for a file the download page no longer writes, so a release would have finished with nothing published and no app would ever have been offered the update.

## 2.0.3

- The Speed Test page opens on the dial now. It used to open on the official route, which has no dial of its own: the page you landed on had a button and two empty fields, and the gauge was one press away where you never saw it.
- The needle follows the measurement while it runs. It used to sit at zero for the whole run and jump when the result landed; now it climbs as the download measures, and keeps the number while the upload measures.

## 2.0.2

- The on/off switch on an app row now works. It was dead to the mouse: the row's own hover button held the click, so the switch, and both rate fields beside it, refused it.
- The block switch keeps the rate you typed. 128 KB/s no longer comes back as 200.
- The Speed Test page has a gauge and three ways to get a number: the official test opens speedtest.net in your browser and keeps the result you read off it, FlowLock measures here through Cloudflare and says so, and the router tab is on the way.
- The line beside an app is its own heartbeat now: it rises with that app's traffic, and goes flat and quiet when the app is idle.
- The title bar is the same glass as the rest of the window, in dark and light.
- Settings shows the update card: the version on this PC, the check, and what a newer version changes.

## Open items (internal, not part of the release)

- The v2.0.4 release tag points at main's head rather than at the commit it was built from (35097c7), so the tag does not reproduce the installer that is attached to it. Correcting it needs a push route and the four junk files cleaned up first. Found 2026-12-31.
