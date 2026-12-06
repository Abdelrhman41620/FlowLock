#pragma once
#include <ostream>
#include <string>
#include "core/connlimit.h"

// CI check of the per-connection limiter: matching order, the rate, and that two
// connections have their own buckets.
inline int RunConnTests(std::ostream& f) {
  int fails = 0;
  auto check = [&](const char* n, bool ok, const std::string& d) {
    if (!ok) fails++;
    f << (ok ? "PASS " : "FAIL ") << n << " " << d << "\n";
  };
  check("parse", connlimit::ParseV4("203.0.113.7") == ((203u << 24) | (113u << 8) | 7u), "203.0.113.7");
  check("parse-bad", connlimit::ParseV4("nope") == 0 && connlimit::ParseV4("1.2.3") == 0 && connlimit::ParseV4("300.1.1.1") == 0, "rejects");
  check("to-text", connlimit::ToText(connlimit::ParseV4("1.1.1.1")) == "1.1.1.1", connlimit::ToText(connlimit::ParseV4("1.1.1.1")));

  connlimit::Rule specific;
  specific.app = "chrome.exe";
  specific.remoteV4 = connlimit::ParseV4("1.1.1.1");
  specific.prefixBits = 32;
  specific.remotePort = 443;
  specific.proto = 6;
  specific.downBps = 100 * 1024;
  connlimit::Rule general;
  general.downBps = 50 * 1024;
  std::vector<connlimit::Rule> rules{specific, general};
  connlimit::Key k;
  k.remote = connlimit::ParseV4("1.1.1.1");
  k.remotePort = 443;
  k.proto = 6;
  check("specific-wins", connlimit::Match(rules, "chrome.exe", k) == &rules[0], "first match");
  connlimit::Key k2 = k;
  k2.remotePort = 80;
  check("general-falls-through", connlimit::Match(rules, "chrome.exe", k2) == &rules[1], "port 80");
  check("other-app-general", connlimit::Match(rules, "firefox.exe", k) == &rules[1], "app mismatch");
  connlimit::Rule off = rules[1];
  off.enabled = false;
  std::vector<connlimit::Rule> only{off};
  check("disabled-rule-ignored", connlimit::Match(only, "chrome.exe", k) == nullptr, "disabled");

  connlimit::Buckets b;
  double t = 0;
  int passed = 0;
  for (int i = 0; i < 200; i++) {
    if (!b.over(0, 100 * 1024, 1024, false, t)) passed++;
    t += 0.001;  // 200 KB offered in 0.2 s at 100 KB/s
  }
  check("rate-about-right", passed >= 15 && passed <= 25, "passed=" + std::to_string(passed));
  // The point of one budget per rule: twenty connections of the same rule
  // together must not get twenty times the rate.
  connlimit::Buckets shared;
  double ts = 0;
  int sharedPassed = 0;
  for (int round = 0; round < 200; round++) {
    for (int c = 0; c < 20; c++) {
      if (!shared.over(7, 100 * 1024, 1024, false, ts)) sharedPassed++;
    }
    ts += 0.001;
  }
  check("one-budget-per-rule", shared.size() == 1 && sharedPassed >= 15 && sharedPassed <= 40,
        "20 connections together passed=" + std::to_string(sharedPassed));
  connlimit::Buckets b2;
  double t3 = 0;
  int p3 = 0;
  for (int i = 0; i < 200; i++) {
    if (!b2.over(0, 0, 1024, false, t3)) p3++;
    t3 += 0.01;
  }
  check("no-rate-no-limit", p3 == 200, "rate 0 passes everything");
  b.prune(1000, 60);
  check("prune", b.size() == 0, "idle buckets removed");

  // Filters: address ranges and ports, without naming an app.
  {
    uint32_t a = 0;
    uint8_t bits = 0;
    check("cidr-parse", connlimit::ParseCidr("192.168.0.0/16", a, bits) && a == connlimit::ParseV4("192.168.0.0") && bits == 16, "192.168.0.0/16");
    check("cidr-plain", connlimit::ParseCidr("1.1.1.1", a, bits) && bits == 32, "no prefix means one address");
    check("cidr-bad", !connlimit::ParseCidr("1.1.1.1/33", a, bits) && !connlimit::ParseCidr("nope/8", a, bits), "rejects");
    connlimit::Rule lan;
    lan.remoteV4 = connlimit::ParseV4("192.168.0.0");
    lan.prefixBits = 16;
    lan.block = true;
    check("range-matches-inside", connlimit::InRange(lan, connlimit::ParseV4("192.168.5.9")), "192.168.5.9 inside /16");
    check("range-excludes-outside", !connlimit::InRange(lan, connlimit::ParseV4("192.169.5.9")), "192.169.5.9 outside");
    connlimit::Rule exact;
    exact.remoteV4 = connlimit::ParseV4("1.1.1.1");
    exact.prefixBits = 32;
    check("exact-not-neighbour", connlimit::InRange(exact, connlimit::ParseV4("1.1.1.1")) && !connlimit::InRange(exact, connlimit::ParseV4("1.1.1.2")), "/32");
    connlimit::Rule any;
    check("no-address-matches-all", connlimit::InRange(any, connlimit::ParseV4("8.8.8.8")), "any");
    connlimit::Rule byLocal;
    byLocal.localPort = 6881;
    byLocal.block = true;
    std::vector<connlimit::Rule> f{byLocal};
    connlimit::Key kk;
    kk.localPort = 6881;
    kk.remote = connlimit::ParseV4("8.8.8.8");
    kk.remotePort = 443;
    check("local-port-filter", connlimit::Match(f, "any.exe", kk) == &f[0], "local port 6881");
    kk.localPort = 6882;
    check("local-port-filter-miss", connlimit::Match(f, "any.exe", kk) == nullptr, "6882");
  }
  // Reordering: the same two rules, a new order, and the winner follows it.
  // The drag in the window is the only part of this that no test can reach.
  {
    connlimit::Rule narrow;
    narrow.app = "chrome.exe";
    narrow.remoteV4 = connlimit::ParseV4("1.1.1.1");
    narrow.prefixBits = 32;
    narrow.remotePort = 443;
    narrow.proto = 6;
    narrow.downBps = 100 * 1024;
    connlimit::Rule wide;
    wide.downBps = 50 * 1024;
    std::vector<connlimit::Rule> r{narrow, wide};
    connlimit::Key kk;
    kk.remote = connlimit::ParseV4("1.1.1.1");
    kk.remotePort = 443;
    kk.proto = 6;
    // The winner is named by what it does (100 KB/s is the narrow rule, 50 the
    // broad one), not by its index: the broad rule matches every connection, so
    // it wins from whatever position it sits in.
    check("reorder-top-wins", connlimit::Match(r, "chrome.exe", kk) == &r[0] && r[0].downBps == 100 * 1024,
          "the narrow rule wins from the top");
    check("reorder-down",
          connlimit::Move(r, 0, 1) && connlimit::Match(r, "chrome.exe", kk) == &r[0] && r[0].downBps == 50 * 1024,
          "moved down, the broad rule wins");
    check("reorder-back",
          connlimit::Move(r, 1, 0) && connlimit::Match(r, "chrome.exe", kk) == &r[0] && r[0].downBps == 100 * 1024,
          "moved back, the narrow rule wins again");
    check("reorder-keeps-everything", r.size() == 2 && r[0].app == "chrome.exe" && r[1].downBps == 50 * 1024, "no rule added or lost");
    check("reorder-bad-index", !connlimit::Move(r, 0, 7) && !connlimit::Move(r, -1, 0) && r.size() == 2 && r[0].app == "chrome.exe", "an out of range move changes nothing");
  }
  return fails ? 1 : 0;
}
