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
    int hz = 60;
    void init(HMONITOR mon, const Config& c, float overrideScale = 0) {
        monitor = mon;
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(mon, &mi);
        DEVMODEW dm{};
        dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
            hz = dm.dmDisplayFrequency;
        UINT x = 96, y = 96;
        GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &x, &y);
        dpi = overrideScale ? overrideScale : x / 96.f;
        vertical = c.side >= 2;
        inward = c.side == 0 || c.side == 3 ? -1.f : 1.f;
        auto r = mi.rcWork;
        float along = vertical ? r.bottom - r.top : r.right - r.left,
              across = vertical ? r.right - r.left : r.bottom - r.top;
        float scale = std::min({dpi, along / (float(c.pins.size() + 2) * (c.size + c.gap) + 48),
                                across / (c.size * 2.15f + 42 + c.margin)});
        icon = scale * c.size;
        step = scale * (c.size + c.gap);
        pad = scale * 12;
        length = c.pins.size() * step - c.gap * scale + pad * 2;
        span = ceilf(std::min(along, length + 2 * icon + 24 * scale));
        depth = ceilf(icon * 2.1f + scale * 40);
        float margin = std::min(scale * c.margin, across - depth);
        float edge = inward < 0 ? across - depth - margin : margin;
        cross = inward < 0 ? depth - pad - icon * .5f - 6 * scale : pad + icon * .5f + 6 * scale;
        int left = r.left + int(vertical ? edge : (along - span) / 2),
            top = r.top + int(vertical ? (along - span) / 2 : edge);
        area = {left, top, left + LONG(vertical ? depth : span), top + LONG(vertical ? span : depth)};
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
    bool onEdge(POINT p, int side) const {
        auto r = mi.rcMonitor;
        if (!PtInRect(&r, p))
            return false;
        float a = vertical ? p.y - area.top : p.x - area.left;
        if (fabsf(a - span * .5f) > length * .5f)
            return false;
        return side == 0   ? p.y >= r.bottom - 2
               : side == 1 ? p.y <= r.top + 1
               : side == 2 ? p.x <= r.left + 1
                           : p.x >= r.right - 2;
    }
};
