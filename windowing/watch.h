#pragma once
#include "core/base.h"
#include "policy.h"
namespace watch {
inline HWND hub{};
inline vector<HWINEVENTHOOK> hooks;
inline bool trackTitles = false;
inline ComPtr<IVirtualDesktopManager> desktops;
inline bool snippingOverlay(HWND h) {
    auto type = cls(h);
    if (type == L"Microsoft-Windows-SnipperCaptureForm")
        return true;
    if (type != L"XamlWindow" && type != L"Windows.UI.Core.CoreWindow")
        return false;
    // The Snipping Tool editor is a regular app. Only preserve a screen-sized selection overlay.
    MONITORINFO mi{sizeof mi};
    if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
        return false;
    auto r = bounds(h);
    auto screen = mi.rcMonitor;
    if (r.left > screen.left || r.top > screen.top || r.right < screen.right || r.bottom < screen.bottom)
        return false;
    DWORD pid{};
    GetWindowThreadProcessId(h, &pid);
    auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    wchar_t path[MAX_PATH]{};
    DWORD length = MAX_PATH;
    bool ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!ok)
        return false;
    auto name = fs::path(path).filename();
    return name == L"ScreenClippingHost.exe" || (type == L"XamlWindow" && name == L"SnippingTool.exe");
}
inline bool desktop(HWND h) {
    if (!h)
        return false;
    auto c = cls(h);
    auto shell = GetShellWindow();
    if (h == shell || h == GetDesktopWindow())
        return true;
    if (c != L"WorkerW" && c != L"Progman")
        return false;
    DWORD a = 0, b = 0;
    GetWindowThreadProcessId(h, &a);
    GetWindowThreadProcessId(shell, &b);
    return a && a == b;
}
inline bool active(HWND h) {
    if (!h || own(h) || !IsWindowVisible(h) || IsIconic(h) || desktop(h))
        return false;
    // A zero-alpha layered overlay can span all monitors without obscuring the Dock.
    if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) {
        BYTE alpha = 255;
        DWORD flags = 0;
        COLORREF key = 0;
        if (GetLayeredWindowAttributes(h, &key, &alpha, &flags) && (flags & LWA_ALPHA) && alpha == 0)
            return false;
    }
    DWORD cloaked = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked)
        return false;
    BOOL here = TRUE;
    if (desktops && SUCCEEDED(desktops->IsWindowOnCurrentVirtualDesktop(h, &here)) && !here)
        return false;
    auto c = cls(h);
    return c != L"Shell_TrayWnd" && c != L"Shell_SecondaryTrayWnd" && c != L"tooltips_class32" &&
           c != L"#32768";
}
inline bool shellAtRest() {
    bool clear = true;
    EnumWindows(
        [](HWND w, LPARAM arg) -> BOOL {
            if (!IsWindowVisible(w) || IsIconic(w) || own(w) || GetWindow(w, GW_OWNER) ||
                (GetWindowLongPtrW(w, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) ||
                !GetWindowTextLengthW(w) || !active(w))
                return TRUE;
            *reinterpret_cast<bool*>(arg) = false;
            return FALSE;
        },
        LPARAM(&clear));
    return clear;
}
inline State inspect(RECT dock, RECT screen, Mode mode, bool previous) {
    HWND fg = GetForegroundWindow();
    State s;
    auto c = cls(fg);
    bool transient = !fg || own(fg) || IsIconic(fg) || c == L"Shell_TrayWnd" ||
                     c == L"Shell_SecondaryTrayWnd" || c == L"ForegroundStaging";
    s.desktop = desktop(fg) || (mode == Mode::Desktop && transient && (previous || shellAtRest()));
    s.switching =
        c == L"MultitaskingViewFrame" || (mode == Mode::Desktop && c == L"XamlExplorerHostIslandWindow");
    if (mode == Mode::Desktop && s.desktop)
        return s;
    if (active(fg)) {
        auto r = bounds(fg);
        auto ex = GetWindowLongPtrW(fg, GWL_EXSTYLE);
        s.fullscreen = !(ex & (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) &&
                       c != L"XamlExplorerHostIslandWindow" && r.left <= screen.left && r.top <= screen.top &&
                       r.right >= screen.right && r.bottom >= screen.bottom &&
                       (!IsZoomed(fg) || !(GetWindowLongPtrW(fg, GWL_STYLE) & WS_CAPTION));
    }
    if (mode == Mode::Intelligent) {
        struct Probe {
            RECT dock;
            bool hit = false;
        } p{dock};
        EnumWindows(
            [](HWND h, LPARAM arg) -> BOOL {
                auto& p = *reinterpret_cast<Probe*>(arg);
                if (!IsWindowVisible(h) || IsIconic(h) || own(h) || !overlap(bounds(h), p.dock))
                    return TRUE;
                if ((GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT) || !active(h))
                    return TRUE;

                p.hit = true;
                return FALSE;
            },
            LPARAM(&p));
        s.covered = p.hit;
    }
    return s;
}
inline void CALLBACK notify(HWINEVENTHOOK, DWORD e, HWND h, LONG obj, LONG child, DWORD, DWORD) {
    if (e >= EVENT_OBJECT_CREATE) {
        if (obj != OBJID_WINDOW || child != CHILDID_SELF)
            return;
        if (e == EVENT_OBJECT_NAMECHANGE && cls(h) != L"CabinetWClass") {
            if (trackTitles && h && GetAncestor(h, GA_ROOT) == h)
                PostMessageW(hub, RECHECK, e, LPARAM(h));
            return;
        }
        // A queued HIDE may arrive after the top-level window has already been destroyed.
        if (auto root = GetAncestor(h, GA_ROOT); root && root != h)
            return;
    }
    PostMessageW(hub, RECHECK, e, 0);
}
inline void start(HWND h) {
    hub = h;
    CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktops));
    for (auto [a, b] : {std::pair{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
                        {EVENT_SYSTEM_SWITCHEND, EVENT_SYSTEM_SWITCHEND},
                        {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
                        {EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND},
                        {EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH},
                        {EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE},
                        {EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE},
                        {EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE},
                        {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}}) {
        auto hook =
            SetWinEventHook(a, b, nullptr, notify, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (!hook)
            throw HRESULT_FROM_WIN32(GetLastError());
        hooks.push_back(hook);
    }
}
inline void stop() {
    for (auto h : hooks)
        UnhookWinEvent(h);
    hooks.clear();
    desktops.Reset();
}
} // namespace watch
