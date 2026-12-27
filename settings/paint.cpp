#include "panel.h"
#include "prism_version.h"
#include <uxtheme.h>

namespace settings {
using surface::mix;
void Panel::draw(Paint& p) {
    auto dc = p.dc;
    static const wchar_t* headings[] = {L"常规", L"布局与尺寸", L"外观与材质", L"应用与文件", L"关于与更新"};
    auto& c = colors;
    if (auxiliary) {
        p.fill(p.clip, c.canvas);
        for (int id : {40, 41, 50, 51, 55}) {
            auto child = GetDlgItem(window, id);
            if (!child)
                continue;
            RECT r;
            GetWindowRect(child, &r);
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&r), 2);
            InflateRect(&r, px(4), px(4));
            p.fill(r, c.border, px(7));
            InflateRect(&r, -1, -1);
            p.fill(r, id == 50 || id == 55 ? c.paper : c.control, px(7) - 1);
        }
        return;
    }
    p.fill(area(0, 0, 800, 552), c.rail);
    auto frame = [&](RECT r, int radius, COLORREF face) {
        p.fill(r, c.border, px(radius));
        InflateRect(&r, -1, -1);
        p.fill(r, face, px(radius) - 1);
    };
    frame(area(196, 8, 594, 534), 16, c.canvas);
    DrawIconEx(dc, px(26), px(32), logo, px(42), px(42), 0, nullptr, DI_NORMAL);
    p.text(area(79, 30, 110, 23), L"PrismDock", strong, c.text);
    p.text(area(79, 52, 110, 20), version, small, c.muted);
    p.text(area(227, 17, 512, 42), headings[page], heading, c.text);
    auto group = [&](int y, int end) { frame(area(211, y, 570, end - y), 13, c.paper); };
    auto divider = [&](int y) { p.fill(area(228, y, 538, 1), mix(c.paper, c.border, .7f)); };
    if (page == General) {
        group(64, 225);
        group(236, 395);
        group(406, 470);
        divider(118);
        divider(169);
        divider(289);
        divider(340);
    } else if (page == Layout) {
        group(64, 187);
        group(197, 470);
        divider(126);
    } else if (page == Appearance) {
        group(64, 171);
        group(185, 470);
        if ((style & 2) && !transparent)
            p.text(area(425, 72, 341, 25), L"系统未启用亚克力，当前使用实色", small, c.muted, DT_RIGHT);
        divider(242);
    } else if (page == Apps) {
        group(64, 137);
        group(147, 280);
        group(291, 470);
        divider(214);
        divider(359);
        p.text(area(228, 414, 538, 31), L"仅隐藏桌面回收站图标。将文件移入回收站前仍会请求确认。", small,
               c.muted);
    } else if (page == About) {
        group(64, 170);
        group(181, 296);
        group(307, 366);
        DrawIconEx(dc, px(228), px(83), logo, px(68), px(68), 0, nullptr, DI_NORMAL);
        p.text(area(312, 83, 420, 38), L"PrismDock", heading, c.text);
        p.text(area(313, 121, 420, 26), L"Windows x64    ·    MIT License", body, c.muted);
    }
    p.text(area(23, 415, 153, 58), status.c_str(), small, c.muted, DT_WORDBREAK);
}

void Panel::drawItem(Paint& p, Item& it) {
    auto dc = p.dc;
    auto h = it.handle;
    auto& c = colors;
    RECT r{};
    GetClientRect(h, &r);
    auto rect = r;
    int id = it.id;
    bool active = IsWindowEnabled(h), focus = GetFocus() == h;
    bool isButton = it.kind == Action || it.kind == Toggle || it.kind == Nav || it.kind == Choice;
    bool down = isButton && (SendMessageW(h, BM_GETSTATE, 0, 0) & BST_PUSHED);
    auto bg = it.kind == Nav ? c.rail : it.page == All ? c.canvas : c.paper;
    auto ink = active ? c.text : mix(c.muted, c.paper, .28f);
    auto action = active ? c.accent : c.muted;
    float hover = active ? it.hover : 0.f;
    p.fill(r, bg);
    wchar_t caption[280]{};
    GetWindowTextW(h, caption, 280);
    auto box = [&](RECT a, int radius, COLORREF face, COLORREF line, int stroke = 1) {
        p.fill(a, line, radius);
        InflateRect(&a, -stroke, -stroke);
        p.fill(a, face, radius - stroke);
    };
    int mid = r.bottom / 2;
    switch (it.kind) {
    case Label:
        p.text(r, caption, id == 118 ? small : body, id == 118 ? c.muted : ink);
        break;
    case Number:
        p.text(r, caption, body, IsWindowEnabled(GetDlgItem(window, id - 40)) ? c.accent : c.muted, DT_RIGHT);
        break;
    case Nav: {
        static constexpr const wchar_t* glyphs[] = {L"\uE713", L"\uE8A9", L"\uE790", L"\uE71D", L"\uE895"};
        bool selected = id == 80 + page;
        if (selected) {
            // Inset tab: a shaded upper lip and a fine reflected edge below.
            p.fill(r, mix(c.highlight, c.text, c.dark ? .13f : .05f), px(10));
            rect.bottom -= std::max(px(1), 1);
            p.fill(rect, mix(c.highlight, RGB(0, 0, 0), c.dark ? .54f : .19f), px(10));
            rect.top += std::max(px(1), 1);
            InflateRect(&rect, -1, 0);
            p.fill(rect, mix(c.highlight, RGB(0, 0, 0), c.dark ? .24f : .07f), px(10) - 1);
            rect.top += px(2);
            p.fill(rect, mix(c.highlight, c.hover, down ? .4f : 0.f), px(9));
        } else if (hover > 0)
            p.fill(r, mix(c.rail, c.hover, hover), px(10));
        p.text(area(10, 0, 34, 42), glyphs[id - 80], symbols, selected ? c.accent : ink, DT_CENTER);
        p.text(area(47, 0, 114, 42), caption, selected ? strong : body, selected ? c.accent : ink);
        break;
    }
    case Toggle: {
        p.text(r, caption, body, ink);
        int w = px(42), hh = px(23), x = r.right - w - 1, y = mid - hh / 2;
        auto on = active ? c.accent : c.muted;
        auto face = mix(mix(c.control, c.hover, hover), on, it.mark);
        auto line = mix(c.muted, on, it.mark);
        box({x, y, x + w, y + hh}, hh / 2, face, line);
        int pad = px(down ? 3 : 4), d = hh - 2 * pad;
        int left = x + pad + int((w - hh) * it.mark + .5f);
        p.fill({left, y + pad, left + d, y + pad + d}, mix(c.muted, c.onAccent, it.mark), d / 2);
        break;
    }
    case Selector: {
        box(r, px(6), mix(c.control, c.hover, hover * .5f), focus ? action : c.border);
        rect.left += px(12);
        rect.right -= px(33);
        p.text(rect, caption, body, ink);
        rect.left = r.right - px(34);
        rect.right = r.right - px(6);
        p.text(rect, L"\uE70D", symbols, c.muted, DT_CENTER);
        break;
    }
    case Slider: {
        RECT thumb{};
        SendMessageW(h, TBM_GETTHUMBRECT, 0, LPARAM(&thumb));
        int center = (thumb.left + thumb.right) / 2;
        int a = (thumb.right - thumb.left) / 2, b = r.right - a;
        int lo = int(SendMessageW(h, TBM_GETRANGEMIN, 0, 0)),
            hi = int(SendMessageW(h, TBM_GETRANGEMAX, 0, 0));
        int anchor = int(SendMessageW(h, TBM_GETTIC, 0, 0));
        if (anchor >= lo && hi > lo) {
            int tick = a + MulDiv(b - a, anchor - lo, hi - lo);
            p.fill({tick, mid + px(10), tick + px(2), mid + px(14)}, c.muted, 1);
        }
        p.fill({a, mid - px(2), b, mid + px(2)}, c.border, px(2));
        if (center > a)
            p.fill({a, mid - px(2), center, mid + px(2)}, action, px(2));
        int rad = px(9);
        box({center - rad, mid - rad, center + rad, mid + rad}, rad, c.control, c.border);
        rad = px(5) + int(px(2) * hover);
        p.fill({center - rad, mid - rad, center + rad, mid + rad}, action, rad);
        break;
    }
    case Choice: {
        bool checked = style == id - 90;
        auto face = checked ? c.highlight : mix(c.control, c.hover, hover);
        box(r, px(8), face, checked ? c.accent : c.border, checked ? px(2) : 1);
        auto swatch = (id & 1) ? RGB(49, 55, 69) : RGB(238, 241, 246);
        auto sw = area(10, 15, 21, 21);
        box(sw, px(6), swatch, RGB(163, 175, 191));
        if (id >= 92) {
            p.fill(area(13, 21, 10, 10), RGB(83, 157, 246), px(4));
            p.fill(area(18, 18, 10, 10), mix(swatch, RGB(168, 147, 255), .65f), px(4));
        }
        r.left += px(34);
        r.right -= px(5);
        p.text(r, caption, body, checked ? c.accent : ink, DT_CENTER);
        break;
    }
    case Action: {
        bool primary = id == IDOK || id == 94;
        auto face = primary ? mix(action, c.onAccent, down ? .22f : .08f * hover)
                            : mix(c.control, c.hover, down ? 1.f : hover * .8f);
        box(r, px(7), face, primary ? face : c.border);
        if (down)
            OffsetRect(&r, 0, 1);
        p.text(r, caption, body, primary ? c.onAccent : ink, DT_CENTER);
        break;
    }
    }
    if (focus && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        GetClientRect(h, &rect);
        InflateRect(&rect, -px(3), -px(3));
        DrawFocusRect(dc, &rect);
    }
}
void Panel::paint(HWND h, Item* item, HDC target) {
    PAINTSTRUCT ps{};
    HDC dest = target ? target : BeginPaint(h, &ps);
    RECT r{};
    if (target || item)
        GetClientRect(h, &r);
    else
        r = ps.rcPaint;
    // UxTheme pools the largest buffer. Bound its size even at 200% DPI.
    int bottom = r.bottom;
    int rows = item ? bottom : std::max(64, 262144 / std::max<int>(1, r.right - r.left));
    while (r.top < bottom) {
        r.bottom = std::min(bottom, int(r.top) + rows);
        HDC dc{};
        BP_PAINTPARAMS params{sizeof params, BPPF_ERASE};
        auto buffer = BeginBufferedPaint(dest, &r, BPBF_TOPDOWNDIB, &params, &dc);
        if (!buffer)
            dc = dest;
        auto saved = SaveDC(dc);
        Paint p{dc, textTheme, colors, r};
        if (buffer)
            GetBufferedPaintBits(buffer, &p.bits, &p.pitch);
        if (item)
            drawItem(p, *item);
        else
            draw(p);
        RestoreDC(dc, saved);
        if (buffer) {
            if (!colors.acrylic || !textTheme)
                BufferedPaintSetAlpha(buffer, nullptr, 255);
            EndBufferedPaint(buffer, TRUE);
        }
        r.top = r.bottom;
    }
    if (!target)
        EndPaint(h, &ps);
}
void Panel::animate() {
    double now = seconds();
    float step = float(1 - std::exp(-std::clamp(now - lastTick, .001, .065) * 28));
    lastTick = now;
    bool more = false;
    for (auto& i : items) {
        bool changed = false;
        auto approach = [&](float& value, bool goal) {
            if (value == float(goal))
                return;
            changed = true;
            value += (float(goal) - value) * step;
            if (std::abs(float(goal) - value) < .018f || reduceMotion || !IsWindowVisible(i.handle))
                value = float(goal);
            else
                more = true;
        };
        approach(i.hover, i.tracking);
        if (i.kind == Toggle)
            approach(i.mark, IsDlgButtonChecked(window, i.id) != 0);
        if (changed)
            InvalidateRect(i.handle, nullptr, FALSE);
    }
    if (!more)
        KillTimer(window, 77);
}
LRESULT CALLBACK Panel::controlProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto& panel = *reinterpret_cast<Panel*>(data);
    auto& it = *std::find_if(panel.items.begin(), panel.items.end(), [&](auto& i) { return i.handle == h; });
    switch (m) {
    case WM_PAINT:
        panel.paint(h, &it);
        return 0;
    case WM_PRINTCLIENT:
        panel.paint(h, &it, HDC(w));
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (it.kind == Slider) {
            RECT thumb{};
            SendMessageW(h, TBM_GETTHUMBRECT, 0, LPARAM(&thumb));
            int x = GET_X_LPARAM(l);
            if (m == WM_LBUTTONDBLCLK || x < thumb.left || x >= thumb.right) {
                RECT channel{};
                SendMessageW(h, TBM_GETCHANNELRECT, 0, LPARAM(&channel));
                int lo = int(SendMessageW(h, TBM_GETRANGEMIN, 0, 0)),
                    hi = int(SendMessageW(h, TBM_GETRANGEMAX, 0, 0));
                int a = channel.left + (thumb.right - thumb.left) / 2,
                    b = channel.right - (thumb.right - thumb.left) / 2;
                int value = m == WM_LBUTTONDBLCLK ? int(SendMessageW(h, TBM_GETTIC, 0, 0))
                                                  : lo + MulDiv(x - a, hi - lo, std::max(1, b - a));
                SendMessageW(h, TBM_SETPOS, TRUE, std::clamp(value, lo, hi));
                SendMessageW(panel.window, WM_HSCROLL, TB_THUMBTRACK, LPARAM(h));
                if (m == WM_LBUTTONDBLCLK)
                    return 0;
            }
        }
        break;
    case WM_MOUSEMOVE:
        if (!it.tracking && it.kind != Label && it.kind != Number) {
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
            it.tracking = TrackMouseEvent(&e) != FALSE;
            SetTimer(panel.window, 77, 15, nullptr);
        }
        break;
    case WM_MOUSELEAVE:
        it.tracking = false;
        SetTimer(panel.window, 77, 15, nullptr);
        break;
    case BM_SETCHECK:
        if (it.kind == Toggle) {
            if (!IsWindowVisible(h))
                it.mark = w == BST_CHECKED;
            else
                SetTimer(panel.window, 77, 15, nullptr);
        }
        break;
    case WM_ENABLE:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_SETTEXT:
    case WM_UPDATEUISTATE:
    case CB_SETCURSEL:
    case TBM_SETPOS:
    case BM_SETSTATE:
    case BM_SETSTYLE: {
        auto result = DefSubclassProc(h, m, w, l);
        InvalidateRect(h, nullptr, FALSE);
        return result;
    }
    }
    return DefSubclassProc(h, m, w, l);
}
} // namespace settings
