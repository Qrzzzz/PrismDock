#pragma once
#include "layout.h"

// The popup never receives focus or pointer input.
struct LabelSurface {
    HBITMAP bitmap{};
    int w{}, h{};
    void* bits{};
    float priorTip{};
    ~LabelSurface() {
        if (bitmap)
            DeleteObject(bitmap);
    }
    void drawLabel(HWND& label, HWND owner, const Layout& l, const Sprite& icon, const wstring& text,
                   bool dark, int axis, bool trash = false) {
        if (!label)
            label = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_TRANSPARENT,
                L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!label)
            return;
        float scale = l.dpi;
        auto px = [scale](int v) { return int(std::round(v * scale)); };
        int shadow = px(17), padding = px(13);
        bool reuse = bitmap && IsWindowVisible(label);
        HDC dc = CreateCompatibleDC(nullptr);
        if (!reuse) {
            SetWindowTextW(label, text.c_str());

            auto font =
                CreateFontW(-px(trash ? 16 : 14), 0, 0, 0, trash ? FW_BOLD : FW_MEDIUM, 0, 0, 0,
                            DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            auto oldFont = SelectObject(dc, font);
            SIZE extent{};
            vector<wstring> lines;
            int widest = 0;
            for (size_t start = 0; start < text.size() && lines.size() < 3;) {
                int fit = 0;
                GetTextExtentExPointW(dc, text.data() + start, int(text.size() - start), px(230), &fit,
                                      nullptr, &extent);
                size_t end = start + std::max(1, fit);
                auto newline = text.find(L'\n', start);
                if (lines.size() == 2 || (start && text[start - 1] == L'\n'))
                    end = text.size();
                else if (newline <= end)
                    end = newline;
                else if (end < text.size()) {
                    auto space = text.rfind(L' ', end);
                    if (space != wstring::npos && space > start + fit / 2)
                        end = space;
                    if (IS_LOW_SURROGATE(text[end]) && end > start + 1)
                        --end;
                }
                auto line = text.substr(start, end - start);
                std::replace(line.begin(), line.end(), L'\n', L' ');
                GetTextExtentPoint32W(dc, line.c_str(), int(line.size()), &extent);
                widest = std::max(widest, int(extent.cx));
                lines.push_back(std::move(line));
                start = end;
                while (start < text.size() && iswspace(text[start]))
                    ++start;
            }
            w = std::clamp(widest, px(30), px(230)) + 2 * (padding + shadow);
            int row = extent.cy + px(2), content = row * int(lines.size());
            h = std::max(px(l.vertical ? 50 : 34), content + px(9)) + 2 * shadow;
            BITMAPINFO info{};
            info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
            if (bitmap)
                DeleteObject(bitmap);
            bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap) {
                auto oldBitmap = SelectObject(dc, bitmap);
                PatBlt(dc, 0, 0, w, h, BLACKNESS);
                SetTextColor(dc, RGB(255, 255, 255));
                SetBkMode(dc, TRANSPARENT);
                int y0 = (h - content) / 2;
                for (auto& line : lines) {
                    RECT caption{shadow + padding, y0, w - shadow - padding, y0 + row};
                    auto ellipsis = line.find(L'\\') == wstring::npos ? DT_END_ELLIPSIS : DT_PATH_ELLIPSIS;
                    DrawTextW(dc, line.c_str(), -1, &caption,
                              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | ellipsis);
                    y0 += row;
                }
                GdiFlush();
                SelectObject(dc, oldBitmap);
            }
            SelectObject(dc, oldFont);
            DeleteObject(font);
        }
        if (bitmap) {
            auto oldBitmap = SelectObject(dc, bitmap);
            int gap = int(icon.size * .5f) + px(15) - shadow;
            int left = int(l.area.left + icon.x) + (l.vertical ? (l.inward > 0 ? gap : -gap - w) : -w / 2);
            int top = int(l.area.top + icon.y) + (l.vertical ? -h / 2 : (l.inward > 0 ? gap : -gap - h));
            auto work = l.mi.rcWork;
            POINT origin{},
                dest{std::clamp(left, int(work.left), std::max(int(work.left), int(work.right) - w)),
                     std::clamp(top, int(work.top), std::max(int(work.top), int(work.bottom) - h))};
            float half = (l.vertical ? h : w) * .5f;
            float limit = std::max(0.f, half - shadow - px(16));
            float point = std::clamp(axis + (l.vertical ? l.area.top - dest.y : l.area.left - dest.x) - half,
                                     -limit, limit);

            auto data = static_cast<DWORD*>(bits);
            float radius = px(11);
            // While following the cursor, only re-shade the strip containing the old and new tip.
            RECT band{0, 0, w, h};
            if (reuse) {
                int low = std::max(0, int(half + std::min(priorTip, point)) - px(18));
                int high = std::min(int(2 * half), int(half + std::max(priorTip, point)) + px(18));
                int depth = shadow + px(4);
                if (l.vertical)
                    band = {l.inward > 0 ? 0 : w - depth, low, l.inward > 0 ? depth : w, high};
                else
                    band = {low, l.inward > 0 ? 0 : h - depth, high, l.inward > 0 ? depth : h};
            }
            priorTip = point;
            for (int y = band.top; y < band.bottom; y++)
                for (int x = band.left; x < band.right; x++) {
                    float dx = fabsf(x + .5f - w * .5f) - w * .5f + shadow + radius;
                    float dy = fabsf(y + .5f - h * .5f) - h * .5f + shadow + radius;
                    float d =
                        sqrtf(std::max(0.f, dx) * std::max(0.f, dx) + std::max(0.f, dy) * std::max(0.f, dy)) -
                        radius + std::min(0.f, std::max(dx, dy));
                    // Join the pointer to the panel before calculating the rim and shadow.
                    float u = x + .5f - w * .5f, v = y + .5f - h * .5f;
                    float along = (l.vertical ? v : u) - point;
                    float outward = -(l.vertical ? u : v) * l.inward;
                    float edge = (l.vertical ? w : h) * .5f - shadow;
                    float tip =
                        (sqrtf(along * along + scale * scale) * .88f + outward - edge - 8 * scale) * .75f;
                    tip = std::max(tip, edge - 3 * scale - outward);
                    float join = std::max(0.f, 2 * scale - std::abs(d - tip));
                    d = std::min(d, tip) - join * join / (8 * scale);
                    float cover = std::clamp(.5f - d, 0.f, 1.f);
                    float rim = std::clamp(d + 1.45f, 0.f, 1.f);
                    float ink = reuse ? 0.f : (data[y * w + x] & 255) / 255.f;
                    float falloff = std::max(0.f, d) / (4.3f * scale);
                    float shade = (.11f + .13f * y / h) * expf(-.5f * falloff * falloff);
                    float panel = dark ? 35.f + rim * 47.f : 250.f - rim * 36.f;
                    float fill = cover * (.93f + .07f * ink);
                    DWORD a = DWORD(.5f + 255 * (fill + shade * (1 - cover)));
                    DWORD value = DWORD(.5f + fill * std::lerp(panel, dark ? 251.f : 27.f, ink));
                    if (trash) {
                        auto channel = [&](float base) {
                            return DWORD(.5f + fill * std::lerp(base + rim * 38.f, 255.f, ink));
                        };
                        data[y * w + x] = (a << 24) | (channel(186) << 16) | (channel(36) << 8) | channel(46);
                    } else
                        data[y * w + x] = (a << 24) | value * 0x010101;
                }
            SIZE size{w, h};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UpdateLayeredWindow(label, nullptr, &dest, &size, dc, &origin, 0, &blend, ULW_ALPHA);
            ShowWindow(label, SW_SHOWNOACTIVATE);
            SelectObject(dc, oldBitmap);
        }
        DeleteDC(dc);
    }
};
