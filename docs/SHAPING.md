# How FlowLock shapes traffic, and what it cannot do

This is the honest version: what NetLimiter actually uses, what we could ship on a
normal Windows PC, and the limits that come with the choice.

## What NetLimiter does

NetLimiter is three parts: a Windows kernel driver (`nldrv`), a service (`nlsvc`) and the
client app. Its own documentation says the driver "works on low system level where
interrupts incoming/outgoing network connections in order to block them or limit their
transfer speed" (https://netlimiter.com/docs/internals/3-netlimiter-components). Because
the limiting happens inside a kernel filter that Windows loads once, it does not fight
with other programs: nothing else installs a competing filter at that layer, and the
service keeps the rules alive when the client is closed.

That design is the reason it "never conflicted with anything". It is also the reason we
cannot copy it exactly.

## The four options on Windows, and what each can really do

| Option | Rate limiting | Blocking | Needs | Conflicts | Verdict |
| --- | --- | --- | --- | --- | --- |
| Own kernel driver (NetLimiter's way) | Yes, exact, per-flow | Yes | A driver signed with an EV certificate plus Microsoft attestation signing | None once loaded | Not shippable for this project |
| Windows Filtering Platform (WFP) callout driver | Yes | Yes | Same as above: WFP callouts live in a kernel driver we would have to sign | None once loaded | Same blocker |
| Per-app firewall rules (WFP, visible in Windows Defender Firewall) | **No** | Yes (block only) | Administrator | Blocks the whole program, not one connection | Block only |
| Policy-based QoS (`New-NetQosPolicy`) | Outbound throttle only | No | Administrator | Can clash with other QoS policies | Outbound only |
| **WinDivert (what FlowLock ships)** | **Yes, TCP/UDP** | **Yes** | Administrator at run time; the WinDivert 2.2.2 driver file, which carries a valid digital signature | Shares the network stack cleanly with other software | **Chosen** |

### Why not our own driver

An unsigned kernel driver will not load on a normal Windows 10/11 machine: the OS refuses
it. Signing requires an EV code-signing certificate (hundreds of dollars a year, with
identity checks) and Microsoft's attestation signing for each build. Shipping a driver
also means every Windows update can break it, and a bug in kernel code is a blue screen,
not a crash. That is not a trade this app should make.

### The two together: Light mode

Firewall rules and QoS policies are exactly what Light mode uses, on purpose: no packet
driver is loaded at all. In exchange it can only block whole programs (a firewall rule
per app, created with the Firewall API and removed on exit) and throttle upload per app
(a QoS policy per app). Download limits, per-connection work and speed measurement all
stay behind the driver. Every rule and policy it creates is named with the FlowLock
prefix, so you can see them in Windows Defender Firewall (group "FlowLock") and in
`Get-NetQosPolicy`, and the app removes them all on exit, on start and on uninstall.

### Why WinDivert

WinDivert is a small, widely used, digitally signed packet filter (Wireshark's dumpcap
and many VPN tools use it). It hands us each packet with the owning process id, we decide
whether to pass, delay or drop it, and we hand it back. That gives real per-app rate
limits and real blocking without writing a driver.

## What FlowLock actually implements

- A token bucket per process, per direction (download and upload), refilled every few
  milliseconds. Packets that arrive when the bucket is empty are queued up to a small
  cap, then dropped, so TCP backs off by itself.
- Blocking: the packet is simply not re-injected.
- Game mode (only after the user presses the button): every process that is not the
  running game, an allowed app (Discord by default) or FlowLock itself is either blocked
  (strict) or limited to the background speed (soft). The user picks which.
- Never touched: DNS (port 53), DHCP (67/68) and loopback. DNS stays alive so a game can
  still resolve names, and the DHCP lease survives a long session.

## The limits, stated plainly

1. **TCP and UDP only.** ICMP and raw IP are passed through untouched. A game that pings
   over ICMP will not be slowed.
2. **Download shaping is tail-drop.** It works by dropping and delaying packets, so a
   hard limit makes TCP retransmit. Limits are accurate to roughly ±10%, not to the byte.
3. **No priority, only limits.** FlowLock cannot make the game's packets jump the queue
   the way DSCP marking or a router's QoS can. What it can do is take bandwidth away from
   everything else, which is what makes the game feel better.
4. **Administrator required.** Without it, the driver will not open and the app says so.
5. **Anti-cheat.** Vanguard (Valorant), Easy Anti-Cheat and BattlEye watch for drivers and
   packet interception. A signed, widely used filter like WinDivert is usually tolerated,
   but it is not guaranteed, and a false positive can cost the account. FlowLock cannot
   promise a game's anti-cheat will be happy; the user decides per game. Light mode loads
   no driver at all, which removes the driver from that question, but FlowLock makes no
   promise about any anti-cheat.
6. **Signatures.** `WinDivert64.sys` carries a valid digital signature, and CI prints the
   signer it finds on every build. `FlowLock.exe` itself is not code-signed: Windows SmartScreen may
   warn the first time it runs. The CI check also verifies the exe is unsigned, so the
   app's wording can never quietly become wrong.
7. **Exclusive fullscreen hides overlays.** The on-screen game-mode button is a normal
   topmost window, so a game running true exclusive fullscreen may cover it. The hotkey
   Ctrl+Alt+G does the same thing from anywhere, and borderless/windowed games show the
   button fine.
8. **Not a firewall replacement.** Nothing is filtered by IP, port or domain; it is per
   process only, and only while FlowLock runs as Administrator.
