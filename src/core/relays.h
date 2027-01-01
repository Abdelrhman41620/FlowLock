#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/vpngate.h"

// The country list behind the VPN tab's Location picker.
//
// It owns when the list is fetched and what is shown while a fetch fails:
//   - one row per country that currently has a relay, with the count;
//   - refreshed when the picker opens, when Start is pressed, and every 30
//     minutes while the tab is open (nothing runs at startup);
//   - the last good response is cached on disk and shown as stale when a
//     refresh fails;
//   - the chosen country is remembered and never changed silently: if it drops
//     out of the list the tab says so and keeps the choice.
// The list itself comes from vpngate, so a different source means replacing
// that module, not this one.
namespace relays {

using Country = vpngate::Country;

// One line into the same on-disk log the relay list fetch writes. It exists so
// a machine we cannot see can say which part of the app reached out, and when.
void Note(const std::string& line);

// While a mode is on, FlowLock does not touch the network at all - that is the
// promise the app makes, and the update check already keeps it. The country
// list is the other thing that refreshes by itself, so it waits: the cached
// list stays on the page, and the refresh happens when the mode is off.
void SetPaused(bool on);

struct Snapshot {
  std::vector<Country> countries;
  bool have = false;       // there is a list to show, fresh or cached
  bool stale = false;      // a refresh failed; this is the last good list
  bool demo = false;       // CI only: a fixed list, no network
  uint64_t fetchedAt = 0;  // unix seconds of the data shown
  int relays = 0;          // total relays in the list
};

std::string CachePathText();
// Where the list came from last time ("" when nothing has answered yet), and
// the plain sentence describing the last failed attempt, so the tab can say why
// instead of "not loaded yet".
std::string LastHost();
std::string LastError();
uint64_t LastTryUnix();

Snapshot Current();   // loads the cache on first use
void Tick();          // per frame: the 30-minute refresh timer
void RefreshAsync();  // fetch in the background; no-op when already busy
bool RefreshNow();    // fetch on this thread; true when it produced a list

std::string SelectedCode();
void Select(const std::string& code);  // "" clears the choice
bool FindSelected(Country* out);       // the chosen country, when it is listed
bool MissingRelay();                   // chosen but no relay right now
int TotalRelays();

// The relays of the last good list.
std::vector<vpngate::Relay> Relays();
// The relay to connect through in a country: reachable first (a real TCP
// connect for the tcp ones), lowest ping, then fastest.
bool PickRelay(const std::string& code, vpngate::Relay& out);

// CI and the self-test only.
// The user's choice: never fall back to a plain-HTTP mirror.
void SetHttpsOnly(bool on);
bool HttpsOnly();

void UseDemoList();
void DebugSet(const std::vector<Country>& list, bool have, bool stale);

}  // namespace relays
