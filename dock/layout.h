#pragma once
#include "core/config.h"
#include "animation/motion.h"
#include "renderer/glass.h"
#include <shellscalingapi.h>
struct Layout {
    MONITORINFOEXW mi{};
    HMONITOR monitor{};
    RECT area{}, rest{};
    bool vertical{};
    float dpi = 1, icon = 0, step = 0, pad = 0, cross = 0, length = 0, span = 0, depth = 0, inward = 1;
    int hz = 60, more = -1, recentCapacity = 0;
    struct Fit {
        int recent;
        float dpi, logical, scale;
        int more;
    };
    static Fit measure(HMONITOR mon, RECT work, const Config& c, float overrideScale = 0) {
        UINT x = 96, y = 96;
        GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &x, &y);
        float dpi = overrideScale ? overrideScale : x / 96.f;
        float along = work.right - work.left, across = work.bottom - work.top;
        if (c.side >= 2)
            std::swap(along, across);
        float logical = c.adaptive
                            ? std::clamp(roundf(std::min(along, across) / dpi / 19.f / 2) * 2, 36.f, 72.f)
                            : float(c.size);
        // Reserve the same hover and drag expansion as the drawing surface.
        int slots = int(c.pins.size());
        int extra = c.appLibrary ? 1 : 0;
        auto width = [&](int recent) { return (slots + recent + extra + 3) * (logical + c.gap) + 48; };
        int recent = c.recent;
        while (recent && width(recent) * dpi > along)
            --recent;
        // The last visible slot becomes the menu. Keep the full pin list in the model.
        if (c.overflow)
            while (slots > 2 && width(0) * dpi > along)
                --slots;
        int firstHidden = slots < int(c.pins.size()) ? slots - 1 : -1;
        return {recent, dpi, logical,
                std::min({dpi, along / width(recent), across / (logical * 2.15f + 42 + c.margin)}),
                firstHidden};
    }
    struct Limits {
        int recent;
        float ratio;
        int hidden = 0;
    };
    static vector<HMONITOR> displays(const Config& c, vector<HMONITOR>* all = nullptr) {
        vector<HMONITOR> monitors, selected;
        EnumDisplayMonitors(
            nullptr, nullptr,
            [](HMONITOR m, HDC, LPRECT, LPARAM data) -> BOOL {
                reinterpret_cast<vector<HMONITOR>*>(data)->push_back(m);
                return TRUE;
            },
            LPARAM(&monitors));
        auto primary = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        for (auto m : monitors) {
            MONITORINFOEXW info{};
            info.cbSize = sizeof info;
            if (GetMonitorInfoW(m, &info) &&
                (c.monitor == L"*" || c.monitor == info.szDevice || (c.monitor.empty() && m == primary)))
                selected.push_back(m);
        }
        if (all)
            *all = std::move(monitors);
        if (selected.empty() && primary)
            selected.push_back(primary);
        return selected;
    }
    static Limits limits(const Config& c, const vector<HMONITOR>& selected) {
        Limits result{c.recent, 1};
        for (auto m : selected) {
            MONITORINFO info{sizeof info};
            if (!GetMonitorInfoW(m, &info))
                continue;
            auto fit = measure(m, info.rcWork, c);
            if (fit.more >= 0)
                result.hidden = std::max(result.hidden, int(c.pins.size()) - fit.more);
            result.recent = std::min(result.recent, fit.recent);
            result.ratio = std::min(result.ratio, fit.scale / fit.dpi);
        }
        return result;
    }
    static bool confirm(HWND owner, const Config& c) {
        auto fit = limits(c, displays(c));
        if (fit.recent == c.recent && fit.ratio >= 1 && !fit.hidden)
            return true;
        wstring text = i18n::fmt(
            L"固定 {0} 项，加上最近使用 {1} 项后，程序坞将超出屏幕可用范围。继续后将先减少最近使用槽位。\n\n",
            {std::to_wstring(c.pins.size()), std::to_wstring(c.recent)});
        text += i18n::fmt(L"最近使用将显示最多 {0} 项", {std::to_wstring(fit.recent)});
        if (fit.hidden)
            text += i18n::fmt(L"，最多有 {0} 个固定项收进「更多」", {std::to_wstring(fit.hidden)});
        if (fit.ratio < 1)
            text += i18n::fmt(L"，程序坞最小将缩至原来的 {0}%",
                              {std::to_wstring(int(std::round(100 * fit.ratio)))});
        text += i18n::tr(L"。固定项会全部保留，空间恢复后自动还原。\n\n是否继续？");
        return MessageBoxW(owner, text.c_str(), i18n::tr(L"程序坞过长"), MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) ==
               IDYES;
    }
    void init(HMONITOR mon, const Config& c, float overrideScale = 0) {
        monitor = mon;
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(mon, &mi);
        DEVMODEW dm{};
        dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
            hz = dm.dmDisplayFrequency;
        auto fit = measure(mon, mi.rcWork, c, overrideScale);
        dpi = fit.dpi;
        float scale = fit.scale, logical = fit.logical;
        more = fit.more;
        recentCapacity = fit.recent;
        int capacity = (more >= 0 ? more + 1 : int(c.pins.size()) + fit.recent) + (c.appLibrary ? 1 : 0);
        vertical = c.side >= 2;
        inward = c.side == 0 || c.side == 3 ? -1.f : 1.f;
        auto r = mi.rcWork;
        float along = vertical ? r.bottom - r.top : r.right - r.left,
              across = vertical ? r.right - r.left : r.bottom - r.top;
        icon = scale * logical;
        step = icon + scale * c.gap;
        pad = scale * 12;
        length = capacity * step - c.gap * scale + pad * 2;
        // A recent item can become pinned and be replaced by another recent item in one drop.
        span = ceilf(std::min(along, length + 2 * icon + 24 * scale + (fit.recent ? step : 0.f)));
        depth = ceilf(icon * 2.1f + scale * 40);
        float margin = std::min(scale * c.margin, across - depth);
        float edge = inward < 0 ? across - depth - margin : margin;
        cross = inward < 0 ? depth - pad - icon * .5f - 6 * scale : pad + icon * .5f + 6 * scale;
        int left = r.left + int(vertical ? edge : (along - span) / 2),
            top = r.top + int(vertical ? (along - span) / 2 : edge);
        area = {left, top, left + LONG(vertical ? depth : span), top + LONG(vertical ? span : depth)};
        resize(capacity - fit.recent, false);
    }
    float divider = 0;
    void resize(int count, bool recent) {
        divider = recent ? std::min(step * .38f, dpi * 18) : 0;
        length = std::max(0, count - 1) * step + icon + pad * 2 + divider;
        int left = area.left, top = area.top;
        rest = box(span * .5f, cross, length * .5f, icon * .5f + pad);
        OffsetRect(&rest, left, top);
    }
    RECT box(float a, float b, float ra, float rb) const {
        if (vertical) {
            std::swap(a, b);
            std::swap(ra, rb);
        }
        return {LONG(a - ra), LONG(b - rb), LONG(ceilf(a + ra)), LONG(ceilf(b + rb))};
    }
    int index(POINT p, int n) const {
        float a = vertical ? p.y : p.x;
        return std::clamp(int(floorf((a - span / 2) / step + n * .5f)), 0, n - 1);
    }
    static RECT edgeZone(const MONITORINFO& mi, float dpi, int side, int width) {
        auto r = mi.rcMonitor, w = mi.rcWork;
        int half = int((80 << width) * dpi);
        int band = std::max(4, int(dpi * 10));
        if (side < 2) {
            int center = w.left + (w.right - w.left) / 2;
            r.left = center - half;
            r.right = center + half;
            if (side == 0)
                r.top = w.bottom - band;
            else
                r.bottom = w.top + band;
        } else {
            int center = w.top + (w.bottom - w.top) / 2;
            r.top = center - half;
            r.bottom = center + half;
            if (side == 2)
                r.right = w.left + band;
            else
                r.left = w.right - band;
        }
        IntersectRect(&r, &r, &mi.rcMonitor);
        return r;
    }
};
