#pragma once
#include "layout.h"

// Only rasterize on a new hover. The layered popup never receives focus or pointer input.
inline void drawLabel(HWND& label, HWND owner, const Layout& l, const Sprite& icon, const wstring& text,
                      bool dark) {
    if (!label)
        label = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_TRANSPARENT,
            L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!label)
        return;
    SetWindowTextW(label, text.c_str());
    float scale = l.dpi;
    auto px = [scale](int v) { return int(std::round(v * scale)); };
    auto font = CreateFontW(-px(14), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                            DEFAULT_PITCH, L"Microsoft YaHei UI");
    HDC dc = CreateCompatibleDC(nullptr);
    auto oldFont = SelectObject(dc, font);
    SIZE extent{};
    GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &extent);
    int shadow = px(17), padding = px(13);
    int w = std::min(px(230), int(extent.cx)) + 2 * (padding + shadow);
    int h = std::max(px(34), int(extent.cy) + px(11)) + 2 * shadow;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    void* bits = nullptr;
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap) {
        auto oldBitmap = SelectObject(dc, bitmap);
        PatBlt(dc, 0, 0, w, h, BLACKNESS);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        RECT caption{shadow + padding, shadow, w - shadow - padding, h - shadow};
        DrawTextW(dc, text.c_str(), -1, &caption,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        GdiFlush();
        auto data = static_cast<DWORD*>(bits);
        float radius = px(11);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float dx = fabsf(x + .5f - w * .5f) - w * .5f + shadow + radius;
                float dy = fabsf(y + .5f - h * .5f) - h * .5f + shadow + radius;
                float d =
                    sqrtf(std::max(0.f, dx) * std::max(0.f, dx) + std::max(0.f, dy) * std::max(0.f, dy)) -
                    radius + std::min(0.f, std::max(dx, dy));
                // Join the pointer to the panel before calculating the rim and shadow.
                float u = x + .5f - w * .5f, v = y + .5f - h * .5f;
                float along = l.vertical ? v : u;
                float outward = -(l.vertical ? u : v) * l.inward;
                float edge = (l.vertical ? w : h) * .5f - shadow;
                float tip = (sqrtf(along * along + scale * scale) * .88f + outward - edge - 8 * scale) * .75f;
                tip = std::max(tip, edge - 3 * scale - outward);
                float join = std::max(0.f, 2 * scale - std::abs(d - tip));
                d = std::min(d, tip) - join * join / (8 * scale);
                float cover = std::clamp(.5f - d, 0.f, 1.f);
                float rim = std::clamp(d + 1.45f, 0.f, 1.f);
                float ink = (data[y * w + x] & 255) / 255.f;
                float falloff = std::max(0.f, d) / (4.3f * scale);
                float shade = (.11f + .13f * y / h) * expf(-.5f * falloff * falloff);
                float panel = dark ? 35.f + rim * 47.f : 250.f - rim * 36.f;
                float fill = cover * (.93f + .07f * ink);
                DWORD a = DWORD(.5f + 255 * (fill + shade * (1 - cover)));
                DWORD value = DWORD(.5f + fill * std::lerp(panel, dark ? 251.f : 27.f, ink));
                data[y * w + x] = (a << 24) | value * 0x010101;
            }
        int gap = int(icon.size * .5f) + px(15) - shadow;
        int x = int(l.area.left + icon.x) + (l.vertical ? (l.inward > 0 ? gap : -gap - w) : -w / 2);
        int y = int(l.area.top + icon.y) + (l.vertical ? -h / 2 : (l.inward > 0 ? gap : -gap - h));
        auto work = l.mi.rcWork;
        POINT origin{}, dest{std::clamp(x, int(work.left), std::max(int(work.left), int(work.right) - w)),
                             std::clamp(y, int(work.top), std::max(int(work.top), int(work.bottom) - h))};
        SIZE size{w, h};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(label, nullptr, &dest, &size, dc, &origin, 0, &blend, ULW_ALPHA);
        ShowWindow(label, SW_SHOWNOACTIVATE);
        SelectObject(dc, oldBitmap);
        DeleteObject(bitmap);
    }
    SelectObject(dc, oldFont);
    DeleteObject(font);
    DeleteDC(dc);
}
