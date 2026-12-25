#include "ui/appicons.h"

int g_appIconPx = 20;

#if defined(_WIN32) && !defined(FLOWLOCK_NO_WINICONS)

#include <windows.h>
#include <d3d11.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <cstdint>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {

struct Entry {
  void* tex = nullptr;  // the icon, or null when extraction failed
  bool tried = false;
};

std::mutex g_mu;
std::unordered_map<std::string, Entry> g_icons;   // "name@px"
std::unordered_map<std::string, std::string> g_paths;  // exe name -> image path

// The full image path of a running process, found by its exe name. Several
// instances share a name and any of them carries the same icon.
bool ResolvePath(const std::string& name, std::string* out) {
  auto it = g_paths.find(name);
  if (it != g_paths.end()) {
    *out = it->second;
    return !out->empty();
  }
  std::wstring want(name.begin(), name.end());
  for (auto& c : want) c = (wchar_t)std::towlower(c);
  std::string found;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap != INVALID_HANDLE_VALUE) {
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
      do {
        std::wstring exe(pe.szExeFile);
        for (auto& c : exe) c = (wchar_t)std::towlower(c);
        if (exe != want) continue;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!h) continue;
        wchar_t buf[MAX_PATH * 2];
        DWORD n = (DWORD)(sizeof(buf) / sizeof(buf[0]));
        const bool ok = QueryFullProcessImageNameW(h, 0, buf, &n) != 0;
        CloseHandle(h);
        if (!ok) continue;
        std::wstring w(buf, n);
        found.assign(w.begin(), w.end());
        break;
      } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
  }
  g_paths[name] = found;
  *out = found;
  return !found.empty();
}

// HICON to a device texture at `px`. Icons are drawn into a top-down 32bpp DIB
// so the alpha the shell hands over is preserved; older icons carry no alpha
// channel and are unmasked through their mask bitmap instead.
void* MakeTexture(ID3D11Device* dev, HICON icon, int px) {
  ICONINFO ii{};
  if (!GetIconInfo(icon, &ii)) return nullptr;
  HDC screen = GetDC(nullptr);
  HDC dc = CreateCompatibleDC(screen);
  if (screen) ReleaseDC(nullptr, screen);
  void* out = nullptr;
  if (dc) {
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = px;
    bi.bV5Height = -px;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00ff0000;
    bi.bV5GreenMask = 0x0000ff00;
    bi.bV5BlueMask = 0x000000ff;
    bi.bV5AlphaMask = 0xff000000;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib && bits) {
      HGDIOBJ old = SelectObject(dc, dib);
      std::memset(bits, 0, (size_t)px * px * 4);
      DrawIconEx(dc, 0, 0, icon, px, px, 0, nullptr, DI_NORMAL);
      SelectObject(dc, old);
      bool anyAlpha = false;
      const uint32_t* p = (const uint32_t*)bits;
      for (int i = 0; i < px * px && !anyAlpha; i++) anyAlpha = (p[i] >> 24) != 0;
      if (!anyAlpha && ii.hbmMask) {
        BITMAP bm{};
        if (GetObject(ii.hbmMask, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
          const int stride = ((bm.bmWidth + 31) / 32) * 4;
          std::vector<uint8_t> mbits((size_t)stride * bm.bmHeight);
          BITMAPINFOHEADER mh{};
          mh.biSize = sizeof(mh);
          mh.biWidth = bm.bmWidth;
          mh.biHeight = -bm.bmHeight;
          mh.biPlanes = 1;
          mh.biBitCount = 1;
          mh.biCompression = BI_RGB;
          if (GetDIBits(dc, ii.hbmMask, 0, bm.bmHeight, mbits.data(), (BITMAPINFO*)&mh,
                        DIB_RGB_COLORS)) {
            for (int y = 0; y < px; y++) {
              for (int x = 0; x < px; x++) {
                const int mx = x * bm.bmWidth / px, my = y * bm.bmHeight / px;
                const uint8_t b = mbits[(size_t)my * stride + mx / 8];
                const bool masked = ((b >> (7 - (mx % 8))) & 1) != 0;
                uint32_t* q = (uint32_t*)bits + (size_t)y * px + x;
                *q = masked ? 0u : (*q | 0xff000000u);
              }
            }
          } else {
            for (int i = 0; i < px * px; i++) ((uint32_t*)bits)[i] |= 0xff000000u;
          }
        }
      }
      D3D11_TEXTURE2D_DESC td{};
      td.Width = (UINT)px;
      td.Height = (UINT)px;
      td.MipLevels = 1;
      td.ArraySize = 1;
      td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
      td.SampleDesc.Count = 1;
      td.Usage = D3D11_USAGE_IMMUTABLE;
      td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      D3D11_SUBRESOURCE_DATA srd{};
      srd.pSysMem = bits;
      srd.SysMemPitch = (UINT)px * 4;
      ID3D11Texture2D* tex = nullptr;
      if (SUCCEEDED(dev->CreateTexture2D(&td, &srd, &tex)) && tex) {
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(dev->CreateShaderResourceView(tex, nullptr, &srv))) out = srv;
        tex->Release();
      }
    }
    if (dib) DeleteObject(dib);
    DeleteDC(dc);
  }
  if (ii.hbmColor) DeleteObject(ii.hbmColor);
  if (ii.hbmMask) DeleteObject(ii.hbmMask);
  return out;
}

void* Extract(const std::string& name, ID3D11Device* dev, int px) {
  std::string path;
  if (!ResolvePath(name, &path)) return nullptr;
  std::wstring wpath(path.begin(), path.end());
  SHFILEINFOW sfi{};
  // No SHGFI_USEFILEATTRIBUTES: the file has to be there, so the icon comes
  // from the exe itself and never from the shell's generic application icon.
  if (!SHGetFileInfoW(wpath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) ||
      !sfi.hIcon)
    return nullptr;
  void* tex = MakeTexture(dev, sfi.hIcon, px);
  DestroyIcon(sfi.hIcon);
  return tex;
}

}  // namespace

void* AppIconFor(const std::string& exeName, void* dev, int px) {
  if (!dev || exeName.empty() || px <= 0) return nullptr;
  const std::string key = exeName + "@" + std::to_string(px);
  std::lock_guard<std::mutex> lock(g_mu);
  auto it = g_icons.find(key);
  if (it != g_icons.end() && it->second.tried) return it->second.tex;
  Entry e;
  e.tried = true;
  e.tex = Extract(exeName, (ID3D11Device*)dev, px);
  g_icons[key] = e;
  return e.tex;
}

bool AppIconStandIn(const std::string&, unsigned*) { return false; }

void AppIconsForget() {
  std::lock_guard<std::mutex> lock(g_mu);
  for (auto& kv : g_icons)
    if (kv.second.tex) ((ID3D11ShaderResourceView*)kv.second.tex)->Release();
  g_icons.clear();
  g_paths.clear();
}

#else

void* AppIconFor(const std::string&, void*, int) { return nullptr; }

// Harness only. Muted hues in the interface's own family, so a review
// screenshot reads as a real app list without pretending to be one.
bool AppIconStandIn(const std::string& exeName, unsigned* rgb) {
  static const unsigned palette[] = {0x4a6f8a, 0x6a5a8f, 0x3f7d6b, 0x8a5a5f,
                                     0x7a6a3f, 0x4f5f8a, 0x7d4a6a, 0x5a7a8a};
  unsigned h = 2166136261u;
  for (unsigned char ch : exeName) h = (h ^ ch) * 16777619u;
  if (rgb) *rgb = palette[h % (sizeof(palette) / sizeof(palette[0]))];
  return true;
}

void AppIconsForget() {}

#endif
