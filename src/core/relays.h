#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The country/relay list behind the VPN tab's Location picker.
//
// The transport underneath is deliberately not chosen yet, so this module owns
// only the shape of the data and how it is kept:
//   - one row per country that currently has a relay, with a count;
//   - refreshed when the picker opens, when Start is pressed, and every 30 min;
//   - the last good list is cached on disk and shown as stale when a refresh
//     fails;
//   - the chosen country is remembered and never changed silently: if it drops
//     out of the list the tab says so and keeps the choice.
// Where the list comes from is a URL in relays-url.txt, so the source can be
// pointed somewhere else (or swapped for another module) without touching the
// picker. With no URL there is no fetch at all, which is the state while the
// data source is unapproved.
namespace relays {

struct Country {
  std::string code;  // ISO 3166-1 alpha-2, upper case
  std::string name;
  int relays = 0;
};

struct Snapshot {
  std::vector<Country> countries;
  bool have = false;       // there is a list to show, fresh or cached
  bool stale = false;      // a refresh failed; this is the last good list
  bool demo = false;       // CI only: a fixed list, no network
  uint64_t fetchedAt = 0;  // unix seconds of the data shown
};

// The URL the list is fetched from ("" when none is set).
std::string UrlText();
void SetUrl(const std::string& url);
std::string CachePathText();

Snapshot Current();  // loads the cache on first use
void Tick();         // per frame: the 30-minute refresh timer
void RefreshAsync(); // fetch in the background; no-op when unset or already busy
bool RefreshNow();   // fetch on this thread; true when it produced a list

std::string SelectedCode();
void Select(const std::string& code);  // "" clears the choice
// The chosen country, when it is in the list.
bool FindSelected(Country* out);
// True when a country is chosen but has no relay in the list right now.
bool MissingRelay();
int TotalRelays();

// Parsing is separate so the source can be swapped without touching it.
bool ParseJson(const std::string& body, std::vector<Country>& out);
// CI and the self-test only.
void UseDemoList();
void DebugSet(const std::vector<Country>& list, bool have, bool stale);

}  // namespace relays
