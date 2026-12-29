# Release notes

What each version changed, in the words the app shows under "Version x is
ready". The build reads the section for the version it is packaging and writes
it into `version.json` as `notes`, so the update card can say what is new
before anything is downloaded. One section per version, `## <version>`.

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
