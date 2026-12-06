# The parity surfaces: where they live in the window

Approved layout for the five surfaces FlowLock gained in the parity work
(priorities, quotas, filters, history, connection log). It keeps mock C's shape:
the rail on the reading-start side, every panel composing its own cards.

The rail gains exactly two entries and nothing more:

- Primary: **Apps, Game mode, Ping, Limits, History**
- Secondary, at the bottom: Connection Doctor, Voice Fix, VPN, Settings, Features, About

## Limits

Three cards, switched by a three-pill control at the top of the tab
(Priorities | Quotas | Filters), so each surface gets the full content width.

**Priorities.** The line at the top: detected capacity down and up, when it was
measured, and a *Measure now* button. Below it one row per app with a
four-position level control (Critical / High / Normal / Low), the app's current
rate, and a quiet marker on rows being held back right now. Under the table, in
plain words: lower levels are only held back while a higher one is actually
sending.

**Quotas.** One row per quota: app or whole machine, used of limit with a bar,
period, what happens at the limit (notify / throttle at N KB/s / block), and the
reset day and hour. Each row carries a top-up field and a reset-now button. The
75/90/98 warnings are colour steps on the bar, never popups.

**Filters.** The rule list in priority order, with drag handles, because first
match wins and the order is the semantics. Columns: app, address range, remote
port, local port, protocol, rate or block, on/off. *Add from a connection*
pre-fills from History and inserts at the **top**, so a broad rule above it can
never silently shadow it. One line states that domain names are not filterable
and why: a domain never appears in a packet, and FlowLock does not touch DNS.

## History

**Usage by day.** An app picker (with all apps summed), a 90-day bar strip, and
a table of date, down, up. Export CSV in the card header.

**Connections.** The decision log, newest first: time, app, remote address and
port, protocol, verdict, and the rule that decided it, with a verdict filter.
Export CSV in the card header. A row's menu offers *limit this connection*, which
opens Filters pre-filled.

Both exports go through the service when the service is running, so a window
that is a client never writes files the service also owns.

## Empty states

No quotas yet, no history yet, no decisions yet each get one sentence saying what
will appear there. Never a blank card.

## The window as a service client

The window stops owning an engine when the service is running. A backend facade
carries the dozen calls the interface already makes (snapshot, totals, quotas,
priorities, history, connections, panic, game engage and disengage, config get
and set, export) with two implementations behind it: the engine in process, or
the service over its pipe using the tested client call. The interface keeps
calling the same names.

Polling: status every 500 ms, snapshot every 250 ms, one small request each. If
the pipe drops, the window says the service stopped instead of showing stale
numbers.
