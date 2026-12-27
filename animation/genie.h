#pragma once
#include "shell/integration.h"

// DWM retains the minimized image. Slice that image across the dock axis rather
// than capturing the desktop or changing the application's style or geometry.
class Genie {
    HWND overlay{}, target{}, foreground{};
    std::array<HTHUMBNAIL, 96> bands{};
    RECT window{}, icon{};
    SIZE size{};
    double started{};
    bool suppressed{}, handedOff{};
    bool vertical{}, reverse{}, restoring{};

    bool draw(float t) {
        auto ease = [](float x) {
            x = std::clamp(x, 0.f, 1.f);
            return x * x * (3 - 2 * x);
        };
        auto blend = [](int a, int b, float f) { return int(std::lround(a + (b - a) * f)); };
        auto strip = [&](int x, int y, int right, int bottom) {
            return vertical ? RECT{y, x, bottom, right} : RECT{x, y, right, bottom};
        };
        const int n = int(bands.size());
        float travel = ease((t - .12f) / .88f);
        int top = blend(window.top, icon.top, travel), bottom = blend(window.bottom, icon.bottom, travel);
        int width = vertical ? size.cy : size.cx, height = vertical ? size.cx : size.cy;
        for (int i = 0; i < n; i++) {
            float distance = (i + .5f) / n;
            if (reverse)
                distance = 1 - distance;
            float pull = ease((t - .38f * distance) / .62f);
            int left = blend(window.left, icon.left, pull), right = blend(window.right, icon.right, pull);
            int a = top + (bottom - top) * i / n, b = top + (bottom - top) * (i + 1) / n;
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY;
            p.fVisible = b > a;
            p.opacity = BYTE(255 * ease((1 - t) * 8));
            p.rcSource = strip(0, height * i / n, width, height * (i + 1) / n);
            p.rcDestination = strip(left, a, right, std::max(a + 1, b));
            if (FAILED(DwmUpdateThumbnailProperties(bands[i], &p)))
                return false;
        }
        return true;
    }

  public:
    static constexpr UINT_PTR timer = 7;
    void stop() {
        if (!overlay)
            return;
        if (suppressed) {
            BOOL disable = FALSE;
            DwmSetWindowAttribute(target, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof disable);
            suppressed = false;
        }
        for (auto& band : bands)
            if (band)
                DwmUnregisterThumbnail(std::exchange(band, nullptr));
        DestroyWindow(std::exchange(overlay, nullptr));
    }
    ~Genie() { stop(); }
    bool begin(HWND dock, HWND app, RECT tile, int side, bool restore) {
        RECT r{};
        if (!IsWindowVisible(app) || !IsWindowEnabled(app) || GetWindow(app, GW_OWNER) ||
            MonitorFromWindow(app, MONITOR_DEFAULTTONULL) != MonitorFromWindow(dock, MONITOR_DEFAULTTONULL))
            return false;
        if (restore) {
            WINDOWPLACEMENT wp{sizeof wp};
            MONITORINFO mi{sizeof mi};
            if (!GetWindowPlacement(app, &wp) ||
                !GetMonitorInfoW(MonitorFromWindow(app, MONITOR_DEFAULTTONEAREST), &mi))
                return false;
            r = wp.rcNormalPosition;
            OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
            if (wp.flags & WPF_RESTORETOMAXIMIZED)
                r = mi.rcWork;
        } else if (!GetWindowRect(app, &r))
            return false;
        if (IsRectEmpty(&r))
            return false;
        RECT area;
        UnionRect(&area, &r, &tile);
        vertical = side >= 2;
        reverse = side == 0 || side == 3;
        auto local = [&](RECT x) {
            OffsetRect(&x, -area.left, -area.top);
            return vertical ? RECT{x.top, x.left, x.bottom, x.right} : x;
        };
        window = local(r);
        icon = local(tile);
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrismGenie";
        RegisterClassW(&wc);
        overlay =
            CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, nullptr, WS_POPUP, area.left, area.top, area.right - area.left,
                            area.bottom - area.top, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!overlay)
            return false;
        SetLayeredWindowAttributes(overlay, 0, 255, LWA_ALPHA);
        target = app;
        handedOff = false;
        restoring = restore;
        foreground = GetForegroundWindow();
        for (auto& band : bands) {
            if (FAILED(DwmRegisterThumbnail(overlay, app, &band))) {
                stop();
                return false;
            }
        }
        if (FAILED(DwmQueryThumbnailSourceSize(bands.front(), &size)) ||
            std::min(size.cx, size.cy) < int(bands.size()) || !draw(restore ? 1.f : 0.f) ||
            !SetTimer(dock, timer, 15, nullptr)) {
            stop();
            return false;
        }
        // Suppress only the target's simultaneous taskbar transition. stop()
        // returns it to normal on completion, interruption and dock teardown.
        BOOL disable = TRUE;
        suppressed = SUCCEEDED(
            DwmSetWindowAttribute(target, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof disable));
        if (!suppressed || !SetWindowPos(overlay, dock, 0, 0, 0, 0,
                                         SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE)) {
            KillTimer(dock, timer);
            stop();
            return false;
        }
        started = seconds();
        return true;
    }
    void tick(HWND dock) {
        if (!overlay)
            return;
        float t = float((seconds() - started) / (restoring ? .36 : .32));
        if (handedOff) {
            if (IsIconic(target) && t < 1.35f)
                return;
            KillTimer(dock, timer);
            stop();
            return;
        }
        bool valid = IsWindowVisible(target) &&
                     (!restoring || (IsIconic(target) && GetForegroundWindow() == foreground));
        if (valid && t < 1 && draw(restoring ? 1 - t : t))
            return;
        if (restoring && valid) {
            handedOff = true;
            integration::activate(target);
            return;
        }
        KillTimer(dock, timer);
        stop();
    }
};
