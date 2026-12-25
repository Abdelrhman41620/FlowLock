#pragma once
#include <windows.h>
struct SHELLEXECUTEINFOW { DWORD cbSize; DWORD fMask; HWND hwnd; LPCWSTR lpVerb, lpFile, lpParameters, lpDirectory; int nShow; HINSTANCE hInstApp; void* lpIDList; LPCWSTR lpClass; HKEY hkeyClass; DWORD dwHotKey; HANDLE hIcon; HANDLE hProcess; };
#define SEE_MASK_NOCLOSEPROCESS 0x00000040
inline HINSTANCE ShellExecuteW(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, int) { return (HINSTANCE)1; }
inline BOOL ShellExecuteExW(SHELLEXECUTEINFOW*) { return 0; }
