#pragma once
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <memory>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <atomic>
#include <thread>
#include <mutex>
#include <filesystem>
#include <fstream>
#include <array>
#include <utility>
using Microsoft::WRL::ComPtr;
using std::vector;
using std::wstring;
namespace fs = std::filesystem;
inline fs::path folder() {
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr, path, 32768);
    return fs::path(path).parent_path();
}
inline double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline bool own(HWND h) {
    DWORD p = 0;
    GetWindowThreadProcessId(h, &p);
    return p == GetCurrentProcessId();
}
inline wstring cls(HWND h) {
    wchar_t c[256]{};
    GetClassNameW(h, c, 256);
    return c;
}
inline RECT bounds(HWND h) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)))
        GetWindowRect(h, &r);
    return r;
}
inline bool overlap(RECT a, RECT b) {
    RECT x;
    return IntersectRect(&x, &a, &b);
}
inline bool trace = false, snapshot = false;
inline void logEvent(const wstring& msg) {
    if (trace) {
        static std::mutex lock;
        std::lock_guard guard(lock);
        static std::wofstream out(folder() / L"glass.log", std::ios::app);
        out << GetTickCount64() << L" " << msg << std::endl;
    }
}
constexpr UINT RECHECK = WM_APP + 1, FRAME = WM_APP + 2, LOST = WM_APP + 3, TRAY = WM_APP + 4,
               ICONS = WM_APP + 5, RESETDOCK = WM_APP + 6, TASKS_READY = WM_APP + 10;
// LOST carries the HRESULT in wParam and the failing operation in lParam.
enum GlassFailure : LPARAM { DeviceLost, CaptureFailed, CaptureLost };
inline void check(HRESULT hr) {
    if (FAILED(hr))
        throw hr;
}
