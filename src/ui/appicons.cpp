#include "ui/appicons.h"
#include "util.h"  // Widen/Narrow: the icon path is UTF-8, not bytes

int g_appIconPx = 20;

#if defined(_WIN32) && !defined(FLOWLOCK_NO_WINICONS)

#include <windows.h>
// The shell's image factory, which renders the exe's own artwork at the pixel
// size the row asks for. It lives in the shell's own header together with the
// UUID IID_PPV_ARGS needs; the image-list API is not used at all, so no
// commctrl.h and no SDK-internal commoncontrols.h.
#include <objbase.h>
#include <shobjidl.h>
#include <d3d11.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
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
  double at = 0;  // when it was tried, so a failure is not final
};

struct PathEntry {
  std::string path;
  double at = 0;
};

std::mutex g_mu;
std::unordered_map<std::string, Entry> g_icons;  // "name@px"
std::unordered_map<std::string, PathEntry> g_paths;  // exe name -> image path

double NowSec() { return (double)GetTickCount64() / 1000.0; }

// The full image path of a running process, found by its exe name. Several
// instances share a name and any of them carries the same icon.
bool ResolvePath(const std::string& name, std::string* out) {
  auto it = g_paths.find(name);
  if (it != g_paths.end()) {
    if (!it->second.path.empty()) {
      *out = it->second.path;
      return true;
    }
    // A name that was not running when it was first asked for is asked again a
    // little later, so an app started after the window opened still gets its
    // own icon instead of an empty slot for the rest of the session.
    if (NowSec() - it->second.at < 15.0) return false;
  }
  // name is UTF-8: widening byte by byte turns every non-ASCII character
  // into two wrong wide characters, the lookup misses and the row ships
  // with an empty slot.
  std::wstring want = Widen(name);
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
        found = Narrow(w);
        break;
      } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
  }
  g_paths[name] = PathEntry{found, NowSec()};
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
      uint32_t* p = (uint32_t*)bits;
      // DrawIconEx blends the icon onto the transparent destination, so a
      // half-covered edge pixel arrives with its colour already multiplied by
      // its alpha. ImGui blends straight alpha, so undo that here or every icon
      // carries a dark rim on a light card.
      for (int i = 0; i < px * px; i++) {
        const uint32_t v = p[i];
        const uint32_t a = v >> 24;
        if (a == 0) continue;
        anyAlpha = true;
        if (a == 255) continue;
        const uint32_t r = std::min(255u, ((v >> 16) & 0xffu) * 255u / a);
        const uint32_t g = std::min(255u, ((v >> 8) & 0xffu) * 255u / a);
        const uint32_t b = std::min(255u, (v & 0xffu) * 255u / a);
        p[i] = (a << 24) | (r << 16) | (g << 8) | b;
      }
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

// A shell bitmap to a device texture. The pixels are copied out with GetDIBits
// and un-premultiplied: the factory multiplies colour by alpha, and ImGui
// blends straight alpha, so without this every icon carries a dark rim.
void* TextureFromBitmap(ID3D11Device* dev, HBITMAP bmp) {
  BITMAP bm{};
  if (!GetObject(bmp, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return nullptr;
  const int w = bm.bmWidth, h = bm.bmHeight;
  std::vector<uint32_t> pix((size_t)w * (size_t)h);
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;  // top-down, the order the texture wants
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  HDC screen = GetDC(nullptr);
  const int lines = screen ? GetDIBits(screen, bmp, 0, (UINT)h, pix.data(), &bi, DIB_RGB_COLORS) : 0;
  if (screen) ReleaseDC(nullptr, screen);
  if (lines == 0) return nullptr;
  bool anyAlpha = false;
  for (uint32_t& v : pix) {
    const uint32_t a = v >> 24;
    if (a == 0) continue;
    anyAlpha = true;
    if (a == 255) continue;
    const uint32_t r = std::min(255u, ((v >> 16) & 0xffu) * 255u / a);
    const uint32_t g = std::min(255u, ((v >> 8) & 0xffu) * 255u / a);
    const uint32_t b = std::min(255u, (v & 0xffu) * 255u / a);
    v = (a << 24) | (r << 16) | (g << 8) | b;
  }
  // No alpha at all means this is not the 32bpp icon the factory promises, so
  // it is refused and the 32px fallback takes over.
  if (!anyAlpha) return nullptr;
  D3D11_TEXTURE2D_DESC td{};
  td.Width = (UINT)w;
  td.Height = (UINT)h;
  td.MipLevels = 1;
  td.ArraySize = 1;
  td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_IMMUTABLE;
  td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA srd{};
  srd.pSysMem = pix.data();
  srd.SysMemPitch = (UINT)w * 4;
  ID3D11Texture2D* tex = nullptr;
  void* out = nullptr;
  if (SUCCEEDED(dev->CreateTexture2D(&td, &srd, &tex)) && tex) {
    ID3D11ShaderResourceView* srv = nullptr;
    if (SUCCEEDED(dev->CreateShaderResourceView(tex, nullptr, &srv))) out = srv;
    tex->Release();
  }
  return out;
}

// The exe's own artwork, rendered by the shell at the exact pixel size the row
// needs: a 40px slot on a 200% screen gets 40 real pixels instead of a fixed
// 32 or 256px icon stretched to fit. The bitmap comes back 32bpp with
// premultiplied alpha.
HBITMAP BitmapFromShell(const std::wstring& path, int px) {
  IShellItemImageFactory* factory = nullptr;
  if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) || !factory)
    return nullptr;
  const SIZE want = {px, px};
  HBITMAP bmp = nullptr;
  // The cast is what the SDK's own samples carry: the flags are an enum and
  // the OR of two of them is an int, which C++ will not narrow back on its own.
  const HRESULT hr =
      factory->GetImage(want, (SIIGBF)(SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK), &bmp);
  factory->Release();
  if (FAILED(hr) || !bmp) return nullptr;
  return bmp;
}

// The shell's plain 32px icon. Needs no COM and no factory, so it is what is
// left when the factory above will not give us anything.
HICON SmallIconFromShell(const std::wstring& path) {
  SHFILEINFOW big{};
  // No SHGFI_USEFILEATTRIBUTES: the file has to be there, so the icon comes
  // from the exe itself and never from the shell's generic application icon.
  if (SHGetFileInfoW(path.c_str(), 0, &big, sizeof(big), SHGFI_ICON | SHGFI_LARGEICON) && big.hIcon)
    return big.hIcon;
  return nullptr;
}

void* Extract(const std::string& name, const std::string& known, ID3D11Device* dev, int px) {
  std::string path = known;
  if (path.empty() && !ResolvePath(name, &path)) return nullptr;
  if (path.empty()) return nullptr;
  const std::wstring wpath = Widen(path);
  // The factory is a shell COM object and the window never initialises COM for
  // itself, so it is done around this call and undone before returning. Only a
  // successful or already-initialised call is balanced, so the app's own COM
  // initialisation is never disturbed.
  const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  HBITMAP bmp = BitmapFromShell(wpath, px);
  if (co == S_OK || co == S_FALSE) CoUninitialize();
  if (bmp) {
    void* tex = TextureFromBitmap(dev, bmp);
    DeleteObject(bmp);
    if (tex) return tex;
  }
  HICON icon = SmallIconFromShell(wpath);
  if (!icon) return nullptr;
  void* tex = MakeTexture(dev, icon, px);
  DestroyIcon(icon);
  return tex;
}

}  // namespace

void* AppIconFor(const std::string& exeName, const std::string& path, void* dev, int px) {
  if (!dev || exeName.empty() || px <= 0) return nullptr;
  // The path the engine handed over wins: it came from the process itself, so
  // it is right even for a process this window is not allowed to open. The
  // lookup by name is the fallback for a row the engine has not identified yet.
  const std::string key = (path.empty() ? exeName : path) + "@" + std::to_string(px);
  std::lock_guard<std::mutex> lock(g_mu);
  auto it = g_icons.find(key);
  if (it != g_icons.end() && it->second.tried) {
    if (it->second.tex) return it->second.tex;
    // A miss is retried now and then, for the same reason a missing path is:
    // the app may have been started since.
    if (NowSec() - it->second.at < 15.0) return nullptr;
  }
  Entry e;
  e.tried = true;
  e.at = NowSec();
  e.tex = Extract(path.empty() ? exeName : std::string(), path, (ID3D11Device*)dev, px);
  g_icons[key] = e;
  return e.tex;
}

void AppIconsForget() {
  std::lock_guard<std::mutex> lock(g_mu);
  for (auto& kv : g_icons)
    if (kv.second.tex) ((ID3D11ShaderResourceView*)kv.second.tex)->Release();
  g_icons.clear();
  g_paths.clear();
}

#else

void* AppIconFor(const std::string&, const std::string&, void*, int) { return nullptr; }

void AppIconsForget() {}

#endif
