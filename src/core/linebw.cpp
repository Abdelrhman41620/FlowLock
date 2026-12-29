#include "core/linebw.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <string>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace linebw {
namespace {

using Clock = std::chrono::steady_clock;
constexpr int kStreams = 4;

// The endpoint is a setting, so it arrives as UTF-8 text and has to reach
// WinHTTP as wide characters. Empty keeps Cloudflare's own host.
std::wstring Wide(const std::string& host) {
  if (host.empty()) return L"speed.cloudflare.com";
  const int n = MultiByteToWideChar(CP_UTF8, 0, host.c_str(), -1, nullptr, 0);
  if (n <= 1) return L"speed.cloudflare.com";
  std::wstring w((size_t)n - 1, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, host.c_str(), -1, w.data(), n);
  return w;
}

// One HTTPS stream. Counts the bytes that moved until the deadline.
void Stream(bool upload, Clock::time_point deadline, std::atomic<uint64_t>* bytes, const std::atomic<bool>* go,
            const std::wstring& host) {
  HINTERNET ses = WinHttpOpen(L"FlowLock-LineMeasure/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
  if (!ses) return;
  WinHttpSetTimeouts(ses, 4000, 4000, 4000, 4000);
  HINTERNET con = WinHttpConnect(ses, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
  if (con) {
    // Cloudflare refuses anything above 100 MB with a 403, and a refused request
    // reads as zero bytes: the download half of the test measured nothing and the
    // page showed 0.00 Mbps while the upload half reported fine. 80 MB is served.
    const wchar_t* path = upload ? L"/__up" : L"/__down?bytes=80000000";
    HINTERNET req = WinHttpOpenRequest(con, upload ? L"POST" : L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (req) {
      const DWORD total = 200u * 1000u * 1000u;
      BOOL sent = WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                                     upload ? total : 0, 0);
      if (sent && upload) {
        std::vector<char> chunk(64 * 1024, 0);
        while (Clock::now() < deadline && (!go || go->load())) {
          DWORD w = 0;
          if (!WinHttpWriteData(req, chunk.data(), (DWORD)chunk.size(), &w) || w == 0) break;
          bytes->fetch_add(w);
        }
      } else if (sent && WinHttpReceiveResponse(req, nullptr)) {
        std::vector<char> buf(64 * 1024);
        while (Clock::now() < deadline && (!go || go->load())) {
          DWORD r = 0;
          if (!WinHttpReadData(req, buf.data(), (DWORD)buf.size(), &r) || r == 0) break;
          bytes->fetch_add(r);
        }
      }
      WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(con);
  }
  WinHttpCloseHandle(ses);
}

double Run(bool upload, int seconds, const std::atomic<bool>* go, const std::wstring& host,
           std::atomic<double>* live) {
  std::atomic<uint64_t> bytes{0};
  auto t0 = Clock::now();
  auto deadline = t0 + std::chrono::seconds(seconds);
  // While the streams run, publish the rate they have managed so far. Without
  // this the page has nothing to point the needle at until the whole run is
  // over, and a dial that sits still for eight seconds then jumps is not a dial
  // that measures. The sampler is the only reader of the counter mid-run.
  std::atomic<bool> sampling{true};
  std::thread sampler;
  if (live) {
    sampler = std::thread([&]() {
      uint64_t prev = 0;
      auto pt = Clock::now();
      while (sampling.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        const auto now = Clock::now();
        const uint64_t cur = bytes.load();
        const double dt = std::chrono::duration<double>(now - pt).count();
        if (dt > 0.05) {
          live->store((double)(cur - prev) / dt);
          prev = cur;
          pt = now;
        }
      }
    });
  }
  std::vector<std::thread> th;
  for (int i = 0; i < kStreams; i++) th.emplace_back(Stream, upload, deadline, &bytes, go, host);
  for (auto& t : th) t.join();
  sampling.store(false);
  if (sampler.joinable()) sampler.join();
  double dt = std::chrono::duration<double>(Clock::now() - t0).count();
  // A run shorter than a second is all connection setup and TCP slow start, so
  // the number would describe the handshake, not the line. It is refused rather
  // than reported, and nothing is subtracted from a longer run.
  if (dt <= 1.0) return 0;
  return (double)bytes.load() / dt;
}

}  // namespace

Result Measure(int seconds, const std::atomic<bool>* go, const std::string& host, std::atomic<int>* phase,
               std::atomic<double>* liveDown, std::atomic<double>* liveUp) {
  Result r;
  seconds = std::clamp(seconds, 3, 15);
  const std::wstring w = Wide(host);
  if (phase) phase->store(1);
  r.downBps = Run(false, seconds, go, w, liveDown);
  // The half that finished keeps its own average on screen while the other
  // half measures: the last sample is a slice, the average is the answer.
  if (liveDown) liveDown->store(r.downBps);
  if (!go || go->load()) {
    if (phase) phase->store(2);
    r.upBps = Run(true, seconds, go, w, liveUp);
    if (liveUp) liveUp->store(r.upBps);
  }
  r.ok = r.downBps > 0 || r.upBps > 0;
  return r;
}

}  // namespace linebw
