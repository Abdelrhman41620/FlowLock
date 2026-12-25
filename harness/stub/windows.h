// Linux stand-in for <windows.h>, used only by the screenshot harness.
// Enough of Win32 for the UI translation units to compile and for the few
// calls the drawing code makes at runtime to behave like no-ops.
#pragma once
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef uint32_t DWORD;
typedef uint32_t UINT;
typedef int INT;
typedef long LONG;
typedef uint64_t ULONG_PTR;
typedef intptr_t LONG_PTR;
typedef uintptr_t UINT_PTR;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef void* HANDLE;
typedef void* HWND;
typedef void* HINSTANCE;
typedef void* HMODULE;
typedef void* HICON;
typedef void* HCURSOR;
typedef void* HBRUSH;
typedef void* HKEY;
typedef void* HMENU;
typedef void* HGDIOBJ;
typedef void* HLOCAL;
typedef void* HMONITOR;
typedef const char* LPCSTR;
typedef const wchar_t* LPCWSTR;
typedef wchar_t* LPWSTR;
typedef char* LPSTR;
typedef DWORD* LPDWORD;
typedef void* LPVOID;
typedef const void* LPCVOID;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define CALLBACK
#define WINAPI
#define APIENTRY
#define CONST const
#define MAKEINTRESOURCEW(i) ((LPCWSTR)((ULONG_PTR)((WORD)(i))))
#define LOWORD(l) ((WORD)(((ULONG_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((ULONG_PTR)(l)) >> 16) & 0xffff))

struct TOKEN_ELEVATION { DWORD TokenIsElevated; };
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };

typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
struct WNDCLASSEXW {
  UINT cbSize; UINT style; WNDPROC lpfnWndProc; int cbClsExtra; int cbWndExtra;
  HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground;
  LPCWSTR lpszMenuName; LPCWSTR lpszClassName; HICON hIconSm;
};

enum { WM_NULL = 0, WM_CREATE = 1, WM_DESTROY = 2, WM_SIZE = 5, WM_CLOSE = 16,
       WM_SYSCOMMAND = 0x112, WM_DPICHANGED = 0x2E0, WM_GETMINMAXINFO = 0x24,
       WM_NCHITTEST = 0x84, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201,
       WM_LBUTTONUP = 0x202, WM_SETCURSOR = 0x20 };
#define SIZE_MINIMIZED 1
#define SIZE_RESTORED 0
#define SC_KEYMENU 0xF100
#define SC_MINIMIZE 0xF020
#define SW_SHOWNORMAL 1
#define SW_RESTORE 9
#define SW_SHOW 5
#define SW_HIDE 0
#define SPI_GETWORKAREA 0x0030
#define IDC_ARROW ((LPCWSTR)32512)
#define IDI_APPLICATION ((LPCWSTR)32512)
#define CREATE_NO_WINDOW 0x08000000
#define STARTF_USESHOWWINDOW 0x00000001
#define GWL_STYLE (-16)
#define WS_OVERLAPPEDWINDOW 0x00CF0000
#define CS_HREDRAW 0x0002
#define CS_VREDRAW 0x0001
#define HKEY_CURRENT_USER ((HKEY)(ULONG_PTR)((LONG)0x80000001))
#define KEY_READ 0x20019
#define KEY_WRITE 0x20006
#define KEY_ALL_ACCESS 0xF003F
#define REG_SZ 1
#define ERROR_SUCCESS 0L
#define CP_UTF8 65001
#define SW_SHOWDEFAULT 10
#define STILL_ACTIVE 259
#define TOKEN_QUERY 0x0008
#define TokenElevation 20

struct STARTUPINFOW {
  DWORD cb; LPWSTR lpReserved, lpDesktop, lpTitle;
  DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
  WORD wShowWindow, cbReserved2; BYTE* lpReserved2; HANDLE hStdInput, hStdOutput, hStdError;
};
struct PROCESS_INFORMATION { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; };

inline LRESULT DefWindowProcW(HWND, UINT, WPARAM, LPARAM) { return 0; }
inline int RegisterClassExW(const WNDCLASSEXW*) { return 1; }
inline HWND CreateWindowExW(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, void*) {
  static int fake = 1;
  return &fake;
}
inline BOOL DestroyWindow(HWND) { return 1; }
inline HCURSOR LoadCursorW(HINSTANCE, LPCWSTR) { return nullptr; }
inline HCURSOR LoadCursor(HINSTANCE h, LPCWSTR n) { return LoadCursorW(h, n); }
inline HICON LoadIconW(HINSTANCE, LPCWSTR) { return nullptr; }
inline HMODULE GetModuleHandleW(LPCWSTR) { static int m = 1; return &m; }
inline DWORD GetModuleFileNameW(HMODULE, LPWSTR buf, DWORD n) {
  const wchar_t* p = L"/FlowLock/FlowLock.exe";
  std::wcsncpy(buf, p, n);
  buf[n - 1] = 0;
  return (DWORD)std::wcslen(buf);
}
inline BOOL ShowWindow(HWND, int) { return 1; }
inline BOOL UpdateWindow(HWND) { return 1; }
inline BOOL SetForegroundWindow(HWND) { return 1; }
inline BOOL IsIconic(HWND) { return 0; }
inline BOOL IsZoomed(HWND) { return 0; }
inline UINT GetDpiForSystem() { return 96; }
inline BOOL SystemParametersInfoW(UINT, UINT, void* pv, UINT) {
  if (pv) { RECT* r = (RECT*)pv; r->left = 0; r->top = 0; r->right = 1920; r->bottom = 1080; }
  return 1;
}
inline DWORD GetFileAttributesW(const wchar_t* p) {
  // Only the font probes and a couple of existence checks reach here.
  if (std::wstring(p).find(L"Fonts") != std::wstring::npos) return INVALID_FILE_ATTRIBUTES;
  return 0x20;
}
inline BOOL CreateProcessW(LPCWSTR, LPWSTR, void*, void*, BOOL, DWORD, void*, LPCWSTR, STARTUPINFOW*, PROCESS_INFORMATION*) {
  return 0;
}
inline BOOL CloseHandle(HANDLE) { return 1; }
inline void Sleep(DWORD) {}
inline BOOL DeleteFileW(const wchar_t*) { return 1; }
#include <ctime>
inline int localtime_s(struct tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : 1; }
inline BOOL OpenProcessToken(HANDLE, DWORD, HANDLE* t) { if (t) *t = nullptr; return 0; }
inline BOOL GetTokenInformation(HANDLE, int, void*, DWORD, DWORD*) { return 0; }
inline HANDLE GetCurrentProcess() { return nullptr; }
inline BOOL SetWindowPos(HWND, HWND, int, int, int, int, UINT) { return 1; }
inline BOOL GetWindowRect(HWND, RECT* r) { if (r) { r->left = 0; r->top = 0; r->right = 1040; r->bottom = 680; } return 1; }
inline HMONITOR MonitorFromWindow(HWND, DWORD) { return nullptr; }
inline BOOL GetClientRect(HWND, RECT* r) { if (r) { r->left = 0; r->top = 0; r->right = 1040; r->bottom = 680; } return 1; }
inline LRESULT SendMessageW(HWND, UINT, WPARAM, LPARAM) { return 0; }
inline BOOL InvalidateRect(HWND, const RECT*, BOOL) { return 1; }
inline int GetSystemMetrics(int) { return 1920; }
inline HGDIOBJ GetStockObject(int) { return nullptr; }
inline void* GetDC(HWND) { return nullptr; }
inline int ReleaseDC(HWND, void*) { return 1; }

// ---- UTF-8 / UTF-16 conversion, implemented for real: the UI shows paths ----
inline int MultiByteToWideChar(UINT cp, DWORD, const char* s, int n, wchar_t* out, int outN) {
  if (cp != CP_UTF8) return 0;
  std::string in(s, n < 0 ? std::strlen(s) : (size_t)n);
  std::wstring w;
  for (size_t i = 0; i < in.size();) {
    unsigned char c = (unsigned char)in[i];
    uint32_t v; int k;
    if (c < 0x80) { v = c; k = 1; }
    else if ((c >> 5) == 6) { v = c & 0x1F; k = 2; }
    else if ((c >> 4) == 14) { v = c & 0x0F; k = 3; }
    else { v = c & 0x07; k = 4; }
    for (int j = 1; j < k && i + j < in.size(); j++) v = (v << 6) | ((unsigned char)in[i + j] & 0x3F);
    if (v > 0xFFFF) {
      v -= 0x10000;
      w.push_back((wchar_t)(0xD800 + (v >> 10)));
      w.push_back((wchar_t)(0xDC00 + (v & 0x3FF)));
    } else {
      w.push_back((wchar_t)v);
    }
    i += k;
  }
  if (outN > 0 && out) {
    size_t c = w.size() < (size_t)outN ? w.size() : (size_t)outN;
    std::wmemcpy(out, w.data(), c);
    if ((int)c < outN) out[c] = 0;
    return (int)c;
  }
  return (int)w.size();
}
inline int WideCharToMultiByte(UINT cp, DWORD, const wchar_t* w, int n, char* out, int outN, const char*, BOOL*) {
  if (cp != CP_UTF8) return 0;
  std::wstring in(w, n < 0 ? std::wcslen(w) : (size_t)n);
  std::string s;
  for (size_t i = 0; i < in.size(); i++) {
    uint32_t v = (uint32_t)in[i];
    if (v >= 0xD800 && v <= 0xDBFF && i + 1 < in.size()) {
      uint32_t lo = (uint32_t)in[i + 1];
      v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
      i++;
    }
    if (v < 0x80) s += (char)v;
    else if (v < 0x800) { s += (char)(0xC0 | (v >> 6)); s += (char)(0x80 | (v & 0x3F)); }
    else if (v < 0x10000) { s += (char)(0xE0 | (v >> 12)); s += (char)(0x80 | ((v >> 6) & 0x3F)); s += (char)(0x80 | (v & 0x3F)); }
    else { s += (char)(0xF0 | (v >> 18)); s += (char)(0x80 | ((v >> 12) & 0x3F)); s += (char)(0x80 | ((v >> 6) & 0x3F)); s += (char)(0x80 | (v & 0x3F)); }
  }
  if (outN > 0 && out) {
    size_t c = s.size() < (size_t)outN ? s.size() : (size_t)outN;
    std::memcpy(out, s.data(), c);
    if ((int)c < outN) out[c] = 0;
    return (int)c;
  }
  return (int)s.size();
}
