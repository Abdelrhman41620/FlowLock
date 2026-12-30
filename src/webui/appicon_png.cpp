#include "webui/appicon_png.h"

#include <windows.h>
#include <objbase.h>
#include <ocidl.h>  // IPropertyBag2, which the encoder hands back
#include <shobjidl.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "util.h"  // Widen: the exe path arrives as UTF-8

using Microsoft::WRL::ComPtr;

namespace {

struct Entry {
  std::string url;  // the finished data URL, empty when it could not be read
  bool tried = false;
  double at = 0;  // when it was tried, so a failure is not final
};

std::mutex g_mu;
std::map<std::string, Entry> g_icons;
int g_budget = 0;
constexpr int kPerFrame = 2;

double NowSec() { return (double)GetTickCount64() / 1000.0; }

std::string Base64(const std::vector<uint8_t>& in) {
  static const char k[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    const uint32_t v = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8) | in[i + 2];
    out.push_back(k[(v >> 18) & 63]);
    out.push_back(k[(v >> 12) & 63]);
    out.push_back(k[(v >> 6) & 63]);
    out.push_back(k[v & 63]);
  }
  if (i + 1 == in.size()) {
    const uint32_t v = (uint32_t)in[i] << 16;
    out.push_back(k[(v >> 18) & 63]);
    out.push_back(k[(v >> 12) & 63]);
    out += "==";
  } else if (i + 2 == in.size()) {
    const uint32_t v = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8);
    out.push_back(k[(v >> 18) & 63]);
    out.push_back(k[(v >> 12) & 63]);
    out.push_back(k[(v >> 6) & 63]);
    out.push_back('=');
  }
  return out;
}

// The shell's bitmap as straight 32bpp BGRA, top row first. GetDIBits takes the
// bitmap's real size, so an icon the shell hands back at a different size than
// asked for is encoded at its own size rather than cropped.
bool PixelsFromBitmap(HBITMAP bmp, std::vector<uint8_t>* out, int* w, int* h) {
  BITMAP bm{};
  if (!GetObjectW(bmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return false;
  *w = bm.bmWidth;
  *h = bm.bmHeight;
  BITMAPV5HEADER bh{};
  bh.bV5Size = sizeof(bh);
  bh.bV5Width = *w;
  bh.bV5Height = -*h;  // negative: top-down, which is what a PNG wants
  bh.bV5Planes = 1;
  bh.bV5BitCount = 32;
  bh.bV5Compression = BI_BITFIELDS;
  bh.bV5RedMask = 0x00FF0000;
  bh.bV5GreenMask = 0x0000FF00;
  bh.bV5BlueMask = 0x000000FF;
  bh.bV5AlphaMask = 0xFF000000;
  out->assign((size_t)(*w) * (size_t)(*h) * 4, 0);
  HDC dc = CreateCompatibleDC(nullptr);
  if (!dc) return false;
  const int lines = GetDIBits(dc, bmp, 0, (UINT)(*h), out->data(), (BITMAPINFO*)&bh, DIB_RGB_COLORS);
  DeleteDC(dc);
  return lines == *h;
}

// The pixels as a PNG in memory, then as the data URL the page's <img> takes.
std::string PngDataUrl(const std::vector<uint8_t>& pixels, int w, int h) {
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory))) ||
      !factory)
    return std::string();
  ComPtr<IStream> stream;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) return std::string();
  ComPtr<IWICBitmapEncoder> encoder;
  if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || !encoder)
    return std::string();
  if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return std::string();
  ComPtr<IWICBitmapFrameEncode> frame;
  ComPtr<IPropertyBag2> props;
  if (FAILED(encoder->CreateNewFrame(&frame, &props)) || !frame) return std::string();
  if (FAILED(frame->Initialize(props.Get()))) return std::string();
  if (FAILED(frame->SetSize((UINT)w, (UINT)h))) return std::string();
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  if (FAILED(frame->SetPixelFormat(&format))) return std::string();
  if (FAILED(frame->WritePixels((UINT)h, (UINT)w * 4, (UINT)pixels.size(),
                                const_cast<BYTE*>(pixels.data()))))
    return std::string();
  if (FAILED(frame->Commit()) || FAILED(encoder->Commit())) return std::string();

  STATSTG stat{};
  if (FAILED(stream->Stat(&stat, STATFLAG_NONAME))) return std::string();
  const ULONG size = (ULONG)stat.cbSize.QuadPart;
  if (size == 0) return std::string();
  LARGE_INTEGER start{};
  start.QuadPart = 0;
  if (FAILED(stream->Seek(start, STREAM_SEEK_SET, nullptr))) return std::string();
  std::vector<uint8_t> png(size);
  ULONG read = 0;
  if (FAILED(stream->Read(png.data(), size, &read)) || read != size) return std::string();
  return "data:image/png;base64," + Base64(png);
}

std::string Extract(const std::string& path, int px) {
  if (path.empty() || px <= 0) return std::string();
  const std::wstring wpath = Widen(path);
  // The shell factory is a COM object and the host's thread owns its own
  // apartment; COM is started around this call and balanced only when this call
  // started it, so nothing here disturbs the host.
  const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  std::string url;
  HBITMAP bmp = nullptr;
  ComPtr<IShellItemImageFactory> factory;
  if (SUCCEEDED(SHCreateItemFromParsingName(wpath.c_str(), nullptr, IID_PPV_ARGS(&factory))) &&
      factory) {
    const SIZE want = {px, px};
    if (FAILED(factory->GetImage(want, (SIIGBF)(SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK), &bmp)))
      bmp = nullptr;
  }
  if (bmp) {
    std::vector<uint8_t> pixels;
    int w = 0, h = 0;
    if (PixelsFromBitmap(bmp, &pixels, &w, &h)) url = PngDataUrl(pixels, w, h);
    DeleteObject(bmp);
  }
  if (co == S_OK || co == S_FALSE) CoUninitialize();
  return url;
}

}  // namespace

void AppIconsFrameTick() {
  std::lock_guard<std::mutex> lock(g_mu);
  g_budget = kPerFrame;
}

std::string AppIconDataUrl(const std::string& path, int px) {
  if (path.empty() || px <= 0) return std::string();
  const std::string key = path + "@" + std::to_string(px);
  {
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_icons.find(key);
    if (it != g_icons.end() && it->second.tried) {
      if (!it->second.url.empty()) return it->second.url;
      // A miss is retried now and then: an exe that was locked, or a path the
      // engine had not filled in yet, can work later.
      if (NowSec() - it->second.at < 15.0) return std::string();
    }
    if (g_budget <= 0) return std::string();
    --g_budget;
  }
  Entry entry;
  entry.tried = true;
  entry.at = NowSec();
  entry.url = Extract(path, px);
  std::lock_guard<std::mutex> lock(g_mu);
  g_icons[key] = entry;
  return entry.url;
}
