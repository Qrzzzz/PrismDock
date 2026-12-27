#include "panel.h"
#include "prism_version.h"
#include <uxtheme.h>

namespace settings {
using surface::mix;
// Keep input and drawing in the same DPI-scaled coordinate space.
struct SliderTrack {
    int left, right, lo, hi, value;
    SliderTrack(HWND h, int inset) {
        RECT r{};
        GetClientRect(h, &r);
        left = inset;
        right = std::max(left + 1, int(r.right) - inset);
        lo = int(SendMessageW(h, TBM_GETRANGEMIN, 0, 0));
        hi = int(SendMessageW(h, TBM_GETRANGEMAX, 0, 0));
        value = int(SendMessageW(h, TBM_GETPOS, 0, 0));
    }
    int x(int v) const { return left + MulDiv(right - left, v - lo, std::max(1, hi - lo)); }
    void drag(HWND h, int cursor, bool finish) const {
        int next = lo + MulDiv(std::clamp(cursor, left, right) - left, hi - lo, right - left);
        if (next != value)
            SendMessageW(h, TBM_SETPOS, FALSE, next);
        if (finish || next != value)
            SendMessageW(GetParent(h), WM_HSCROLL, finish ? TB_THUMBPOSITION : TB_THUMBTRACK, LPARAM(h));
    }
};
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
    auto title = area(227, 17, 512, 42);
    OffsetRect(&title, pageShift, 0);
    p.text(title, headings[page], heading, c.text);
    if (page == Layout || page == Appearance || page == Apps)
        p.text(area(460, 17, 306, 42), L"长刻度为默认值，双击滑块恢复", small, c.muted, DT_RIGHT);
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
        p.text(area(228, 414, 538, 31), L"隐藏后，回收站会固定在 PrismDock 中。恢复桌面图标后可取消固定。",
               small, c.muted);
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
    case Label: {
        static constexpr const wchar_t* help[] = {L"手动设置基准尺寸", L"相邻图标的距离", L"程序坞边角弧度",
                                                  L"距工作区边缘",     L"玻璃整体可见度", L"边缘扭曲程度",
                                                  L"背景模糊范围",     L"主题色覆盖程度", L"设为 0 可关闭"};
        const wchar_t* detail = nullptr;
        if (id >= 120 && id <= 128)
            detail = help[id - 120];
        if (id == 116)
            detail = L"只影响最近使用，不影响固定项";
        if (id == 110) {
            auto mode = SendDlgItemMessageW(window, 10, CB_GETCURSEL, 0, 0);
            detail = mode == 0   ? L"应用获得焦点时隐藏"
                     : mode == 1 ? L"窗口覆盖程序坞时隐藏"
                                 : L"全屏应用前自动隐藏";
        }
        if (detail) {
            auto line = r;
            line.bottom = px(19);
            p.text(line, caption, body, ink);
            r.top = line.bottom;
            p.text(r, detail, small, c.muted);
            break;
        }
        p.text(r, caption, id == 118 ? small : body, id == 118 ? c.muted : ink);
        break;
    }
    case Number:
        InflateRect(&r, -px(1), -px(4));
        p.fill(r, mix(c.paper, c.accent, c.dark ? .13f : .075f), px(8));
        p.text(r, caption, body, action, DT_CENTER);
        break;
    case Nav: {
        static constexpr const wchar_t* glyphs[] = {L"\uE713", L"\uE8A9", L"\uE790", L"\uE71D", L"\uE895"};
        bool selected = id == 80 + page;
        if (it.mark > 0) {
            InflateRect(&r, -int(px(9) * (1 - it.mark)), -int(px(4) * (1 - it.mark)));
            rect = r;
            auto highlight = mix(c.rail, c.highlight, it.mark);
            // Soft contact shadow below a raised, top-lit face.
            auto shadow = mix(c.rail, RGB(0, 0, 0), it.mark * (c.dark ? .32f : .12f));
            rect.top += px(3);
            p.fill(rect, shadow, px(10));
            rect = r;
            rect.bottom -= px(down ? 1 : 3);
            rect.top += px(down ? 2 : 0);
            p.fill(rect, mix(highlight, RGB(255, 255, 255), it.mark * (c.dark ? .27f : .82f)), px(10));
            rect.top += std::max(1, px(1));
            InflateRect(&rect, -1, 0);
            p.fill(rect, mix(highlight, c.control, it.mark * (down ? .1f : .33f)), px(10) - 1);
        } else if (hover > 0)
            p.fill(r, mix(c.rail, c.hover, hover), px(10));
        p.text(area(10, 0, 34, 42), glyphs[id - 80], symbols, mix(ink, c.accent, it.mark), DT_CENTER);
        p.text(area(47, 0, 114, 42), caption, selected ? strong : body, mix(ink, c.accent, it.mark));
        break;
    }
    case Toggle: {
        if (id == 31 || id == 35) {
            auto line = r;
            line.bottom = px(20);
            p.text(line, caption, body, ink);
            line.top = line.bottom;
            line.bottom = r.bottom;
            p.text(line,
                   id == 31 ? L"背景刷新上限为 30 帧 / 秒"
                            : L"随屏幕和项目数量调整，拖动图标大小可切换为手动",
                   small, c.muted);
        } else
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
        SliderTrack track(h, px(16));
        int center = track.x(track.value);
        bool pressed = GetCapture() == h;
        float emphasis = pressed || focus ? 1.f : hover;
        int half = px(3);
        auto rest = mix(c.border, c.muted, .14f);
        p.fill({track.left, mid - half, track.right, mid + half}, rest, half);
        if (center > track.left)
            p.fill({track.left, mid - half, center, mid + half}, action, half);
        int anchor = int(SendMessageW(h, TBM_GETTIC, 0, 0));
        for (int v = track.lo; v <= track.hi; ++v) {
            int x = track.x(v);
            bool major = v == anchor;
            int width = major ? px(3) : 1;
            p.fill({x - width / 2, mid + px(major ? 9 : 12), x + (width + 1) / 2, mid + px(16)},
                   major ? action : mix(c.paper, c.muted, .48f), width / 2);
        }
        auto disc = [&](int radius, COLORREF color, int dy = 0) {
            p.fill({center - radius, mid - radius + dy, center + radius, mid + radius + dy}, color, radius);
        };
        int rad = px(9) + int(px(2) * emphasis);
        if (emphasis > 0)
            disc(rad + px(4), mix(c.paper, action, emphasis * .18f));
        disc(rad, mix(c.paper, c.text, .16f), px(2));
        disc(rad, action);
        disc(rad - px(3), pressed ? c.highlight : c.control);
        if (track.value == anchor)
            disc(px(2), action);
        break;
    }
    case Choice: {
        bool checked = style == id - 90;
        auto face = checked ? c.highlight : mix(c.control, c.hover, hover);
        box(r, px(8), face, checked ? c.accent : c.border, checked ? px(2) : 1);
        auto swatch = (id & 1) ? RGB(45, 51, 67) : RGB(244, 247, 252);
        auto sw = area(8, 14, 28, 23);
        auto tint = id >= 92 ? mix(swatch, RGB(114, 160, 245), .48f) : swatch;
        box(sw, px(5), tint, mix(swatch, c.muted, .65f));
        p.fill(area(17, 17, 16, 17),
               id >= 92 ? mix(swatch, RGB(170, 147, 255), .3f) : mix(swatch, c.muted, .15f), px(3));
        p.fill(area(10, 20, 5, 3), (id & 1) ? RGB(163, 203, 255) : RGB(40, 105, 205), px(1));
        r.left += px(37);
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
    if (focus && it.kind != Slider && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        if (it.kind == Nav) {
            p.fill(area(4, 12, 3, 16), c.accent, px(2));
            return;
        }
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
void Panel::startMotion() {
    if (!lastTick) {
        lastTick = seconds();
        SetTimer(window, 77, 15, nullptr);
    }
}
void Panel::animate() {
    double now = seconds();
    float step = float(1 - std::exp(-std::clamp(now - lastTick, .001, .065) * 21));
    lastTick = now;
    bool more = false;
    bool instant = !motionEnabled();
    if (direction) {
        double t = instant ? 0 : std::max(0., 1. - (now - transitionStart) / .205);
        int offset = direction * int(std::round(px(11) * t * t * t));
        if (offset != pageShift) {
            shiftPage(offset);
            auto title = area(211, 16, 560, 45);
            InvalidateRect(window, &title, FALSE);
        }
        if (!offset)
            direction = 0;
        else
            more = true;
    }
    for (auto& i : items) {
        bool changed = false;
        auto approach = [&](float& value, bool goal) {
            if (value == float(goal))
                return;
            changed = true;
            value += (float(goal) - value) * step;
            if (std::abs(float(goal) - value) < .018f || instant || !IsWindowVisible(i.handle))
                value = float(goal);
            else
                more = true;
        };
        approach(i.hover, i.tracking);
        if (i.kind == Nav)
            approach(i.mark, i.id == 80 + page);
        if (i.kind == Toggle)
            approach(i.mark, IsDlgButtonChecked(window, i.id) != 0);
        if (changed)
            InvalidateRect(i.handle, nullptr, FALSE);
    }
    if (!more) {
        KillTimer(window, 77);
        lastTick = 0;
    }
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
            SetFocus(h);
            SliderTrack track(h, panel.px(16));
            if (m == WM_LBUTTONDBLCLK) {
                SendMessageW(h, TBM_SETPOS, TRUE, SendMessageW(h, TBM_GETTIC, 0, 0));
                SendMessageW(panel.window, WM_HSCROLL, TB_THUMBPOSITION, LPARAM(h));
                return 0;
            }
            int delta = GET_X_LPARAM(l) - track.x(track.value);
            RECT bounds{};
            GetClientRect(h, &bounds);
            int dy = GET_Y_LPARAM(l) - bounds.bottom / 2;
            panel.grabOffset = std::hypot(delta, dy) <= panel.px(11) ? delta : 0;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            if (panel.grabOffset == 0)
                track.drag(h, GET_X_LPARAM(l), false);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (it.kind == Slider && GetCapture() == h) {
            SliderTrack(h, panel.px(16)).drag(h, GET_X_LPARAM(l) - panel.grabOffset, true);
            ReleaseCapture();
            return 0;
        }
        break;
    case WM_CANCELMODE:
        if (it.kind == Slider && GetCapture() == h)
            ReleaseCapture();
        break;
    case WM_CAPTURECHANGED:
        InvalidateRect(h, nullptr, FALSE);
        break;
    case WM_MOUSEMOVE:
        if (it.kind == Slider && GetCapture() == h) {
            SliderTrack(h, panel.px(16)).drag(h, GET_X_LPARAM(l) - panel.grabOffset, false);
            return 0;
        }
        if (!it.tracking && it.kind != Label && it.kind != Number) {
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
            it.tracking = TrackMouseEvent(&e) != FALSE;
            panel.startMotion();
        }
        break;
    case WM_MOUSELEAVE:
        it.tracking = false;
        panel.startMotion();
        break;
    case BM_SETCHECK:
        if (it.kind == Toggle) {
            if (!IsWindowVisible(h))
                it.mark = w == BST_CHECKED;
            else
                panel.startMotion();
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
