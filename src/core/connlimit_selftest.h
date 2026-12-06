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
    if (!b.over(k, 100 * 1024, 1024, false, t)) passed++;
    t += 0.001;  // 200 KB offered in 0.2 s at 100 KB/s
  }
  check("rate-about-right", passed >= 15 && passed <= 25, "passed=" + std::to_string(passed));
  connlimit::Key k3 = k;
  k3.remotePort = 80;
  int p2 = 0;
  double t2 = 0;
  for (int i = 0; i < 200; i++) {
    if (!b.over(k3, 100 * 1024, 1024, false, t2)) p2++;
    t2 += 0.001;
  }
  check("per-connection-independent", p2 >= 15 && p2 <= 25, "passed=" + std::to_string(p2));
  connlimit::Buckets b2;
  double t3 = 0;
  int p3 = 0;
  for (int i = 0; i < 200; i++) {
    if (!b2.over(k, 0, 1024, false, t3)) p3++;
    t3 += 0.01;
  }
  check("no-rate-no-limit", p3 == 200, "rate 0 passes everything");
  b.prune(1000, 60);
  check("prune", b.size() == 0, "idle buckets removed");
  return fails ? 1 : 0;
}
