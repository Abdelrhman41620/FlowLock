// Linux stand-in for the D3D11/DXGI headers: just enough to compile the
// window code. The harness never creates a device; it rasterises the ImGui
// draw data itself.
#pragma once
#include <cstdint>
#include <windows.h>
typedef long HRESULT;
#define S_OK 0L
#define E_FAIL ((HRESULT)0x80004005L)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define IID_PPV_ARGS(pp) __uuidof(**pp), (void**)(pp)
#define __uuidof(x) 0
#define D3D11_SDK_VERSION 7
#define DXGI_FORMAT_R8G8B8A8_UNORM 28
#define DXGI_FORMAT_UNKNOWN 0
#define DXGI_USAGE_RENDER_TARGET_OUTPUT 32
#define DXGI_SWAP_EFFECT_DISCARD 0
enum D3D_DRIVER_TYPE { D3D_DRIVER_TYPE_HARDWARE = 1, D3D_DRIVER_TYPE_WARP = 5 };
enum D3D_FEATURE_LEVEL { D3D_FEATURE_LEVEL_11_0 = 0xb000, D3D_FEATURE_LEVEL_10_0 = 0xa000 };
struct DXGI_SWAP_CHAIN_DESC {
  struct { UINT Width, Height, RefreshRateNum, RefreshRateDen, Format, ScanlineOrdering, Scaling; } BufferDesc;
  UINT BufferCount; UINT BufferUsage; HWND OutputWindow;
  struct { UINT Count, Quality; } SampleDesc;
  int Windowed; UINT SwapEffect;
};
struct ID3D11RenderTargetView { void Release() {} };
struct ID3D11Texture2D { void Release() {} };
struct ID3D11Device {
  HRESULT CreateRenderTargetView(ID3D11Texture2D*, void*, ID3D11RenderTargetView** out) {
    if (out) *out = nullptr;
    return E_FAIL;
  }
  void Release() {}
};
struct ID3D11DeviceContext {
  void OMSetRenderTargets(UINT, ID3D11RenderTargetView**, void*) {}
  void ClearRenderTargetView(ID3D11RenderTargetView*, const float*) {}
  void Release() {}
};
struct IDXGISwapChain {
  HRESULT GetBuffer(UINT, int, void** out) { if (out) *out = nullptr; return E_FAIL; }
  HRESULT ResizeBuffers(UINT, UINT, UINT, UINT, UINT) { return S_OK; }
  HRESULT Present(UINT, UINT) { return S_OK; }
  void Release() {}
};
inline HRESULT D3D11CreateDeviceAndSwapChain(void*, D3D_DRIVER_TYPE, void*, UINT, const D3D_FEATURE_LEVEL*, UINT,
                                             UINT, void*, IDXGISwapChain**, ID3D11Device**, D3D_FEATURE_LEVEL*,
                                             ID3D11DeviceContext**) {
  return E_FAIL;
}
