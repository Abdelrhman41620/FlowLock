#pragma once
#include <windows.h>
inline LONG RegOpenKeyExW(HKEY, LPCWSTR, DWORD, DWORD, HKEY* out) { if (out) *out = nullptr; return 1; }
inline LONG RegQueryValueExW(HKEY, LPCWSTR, DWORD*, DWORD*, BYTE*, DWORD*) { return 1; }
inline LONG RegSetValueExW(HKEY, LPCWSTR, DWORD, DWORD, const BYTE*, DWORD) { return 1; }
inline LONG RegCloseKey(HKEY) { return 0; }
