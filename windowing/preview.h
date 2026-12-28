#pragma once
#include "windowing/watch.h"
#include "shell/integration.h"
#include "windowing/surface.h"
class PreviewPanel {
    HWND h = nullptr, source = nullptr, peek = nullptr;
    HTHUMBNAIL large{};
    int hoverTile = -1, pressed = -1;
    bool closeHot{};
    int first{}, rows{}, pad{}, wheel{};
    int totalRows() const { return (int(items.size()) + cols - 1) / cols; }
    int end() const { return std::min(int(items.size()), first + rows * cols); }
    RECT closeBox(int index) const {
        index -= first;
        int right = (index % cols + 1) * cell, bottom = (index / cols + 1) * height;
        return {right - footer, bottom - footer, right, bottom};
    }
    static constexpr UINT_PTR dismiss = 1, reveal = 2;
    bool animate{}, retiring{}, fadingPeek{};
    float opacity{}, peekAlpha{};
    double last{}, next{}, interval{};
    void schedule() {
        if (!next) {
            last = seconds();
            next = last + interval;
        }
    }
    void hidePeek() {
        peekAlpha = 0;
        fadingPeek = false;
        if (large)
            DwmUnregisterThumbnail(std::exchange(large, nullptr));
        if (peek)
            DestroyWindow(std::exchange(peek, nullptr));
    }
    void showPeek() {
        if (closeHot || hover < 0 || hover >= int(items.size()))
            return;
        hidePeek();
        auto target = items[hover].handle;
        if (!items[hover].valid() || target == GetForegroundWindow())
            return;
        RECT r{};
        if (IsIconic(target)) {
            WINDOWPLACEMENT placement{sizeof placement};
            if (!GetWindowPlacement(target, &placement))
                return;
            r = placement.rcNormalPosition;
            MONITORINFO mi{sizeof mi};
            if (GetMonitorInfoW(MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST), &mi))
                OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
        } else if (!GetWindowRect(target, &r))
            return;
        if (IsRectEmpty(&r))
            return;
        // Keep the target's focus, minimized state and Z order unchanged.
        peek = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                               L"STATIC", L"", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!peek)
            return;
        peekAlpha = animate ? 0 : 1;
        SetLayeredWindowAttributes(peek, 0, BYTE(peekAlpha * 255), LWA_ALPHA);
        if (animate)
            schedule();
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION;
        props.fVisible = TRUE;
        GetClientRect(peek, &props.rcDestination);
        if (FAILED(DwmRegisterThumbnail(peek, target, &large)) ||
            FAILED(DwmUpdateThumbnailProperties(large, &props))) {
            hidePeek();
            return;
        }
        SetWindowPos(peek, source ? source : h, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    struct Item {
        HWND handle;
        integration::Caption caption;
        DWORD thread = GetWindowThreadProcessId(handle, nullptr);
        bool valid() const {
            return thread && GetWindowThreadProcessId(handle, nullptr) == thread && IsWindowVisible(handle);
        }
        HTHUMBNAIL thumbnail{};
        SIZE size{};
        float highlight{};
    };
    vector<Item> items;
    surface::Palette colors{};
    HTHEME theme{};
    void tick(double now, bool instant = false) {
        float dt = instant ? 1.f : float(now - last);
        last = now;
        bool more = false;
        auto step = [&](float& v, bool show, float duration) {
            float next = std::clamp(v + (show ? dt : -dt) / duration, 0.f, 1.f);
            more |= next != float(show);
            return std::exchange(v, next) != next;
        };
        if (step(opacity, !retiring, retiring ? .10f : .12f))
            SetLayeredWindowAttributes(h, 0, BYTE(opacity * 255), LWA_ALPHA);
        if (retiring && opacity == 0) {
            close();
            return;
        }
        if (peek && step(peekAlpha, !fadingPeek, .13f)) {
            SetLayeredWindowAttributes(peek, 0, BYTE(peekAlpha * 255), LWA_ALPHA);
        }
        if (fadingPeek && !peekAlpha)
            hidePeek();
        for (int i = first; i < end(); ++i) {
            if (!step(items[i].highlight, i == hover, .095f))
                continue;
            int x = i % cols * cell, bottom = ((i - first) / cols + 1) * height;
            RECT r{x, bottom - footer, x + cell, bottom};
            InvalidateRect(h, &r, FALSE);
        }
        next = more ? (now - next < interval * .25 ? next : now) + interval : 0;
    }
    void placeThumbnails() {
        for (int i = 0; i < int(items.size()); i++) {
            auto& item = items[i];
            auto sz = item.size;
            if (!item.thumbnail || sz.cx < 1 || sz.cy < 1 || height <= footer + 2 * pad || cell <= 2 * pad)
                continue;
            if (i < first || i >= end()) {
                DWM_THUMBNAIL_PROPERTIES hidden{};
                hidden.dwFlags = DWM_TNP_VISIBLE;
                DwmUpdateThumbnailProperties(item.thumbnail, &hidden);
                continue;
            }
            float scale = std::min(float(cell - 2 * pad) / sz.cx, float(height - footer - 2 * pad) / sz.cy);
            int a = int(sz.cx * scale), b = int(sz.cy * scale), left = (i % cols) * cell + (cell - a) / 2,
                top = ((i - first) / cols) * height + (height - footer - b) / 2;
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY;
            p.fVisible = TRUE;
            p.opacity = 255;
            p.rcDestination = {left, top, left + a, top + b};
            DwmUpdateThumbnailProperties(item.thumbnail, &p);
        }
    }
    void scroll(int row) {
        int offset = std::clamp(row, 0, totalRows() - rows) * cols;
        if (offset == first)
            return;
        KillTimer(h, reveal);
        hidePeek();
        if (hover >= 0)
            items[hover].highlight = 0;
        hover = pressed = -1;
        closeHot = false;
        first = offset;
        placeThumbnails();
        InvalidateRect(h, nullptr, FALSE);
    }
    void select(int index) {
        if (index >= 0 && index < first)
            scroll(index / cols);
        else if (index >= end())
            scroll(index / cols - rows + 1);
        if (index == hover)
            return;
        KillTimer(h, reveal);
        bool switching = peek && index >= 0;
        hover = index;
        if (animate) {
            fadingPeek = peek != nullptr;
            schedule();
        } else {
            hidePeek();
            tick(seconds(), true);
        }
        if (hover >= 0)
            SetTimer(h, reveal, switching ? 135 : 240, nullptr);
    }
    void choose(int i) {
        if (i < 0 || i >= int(items.size()))
            return;
        auto target = items[i].handle;
        // Transfer focus while the chooser still owns the foreground. WM_ACTIVATE may close it.
        if (items[i].valid())
            integration::activate(target);
        close();
    }
    void paint(HWND window) {
        PAINTSTRUCT ps{};
        HDC target = BeginPaint(window, &ps);
        RECT r = ps.rcPaint;
        HDC dc{};
        auto buffer = BeginBufferedPaint(target, &r, BPBF_TOPDOWNDIB, nullptr, &dc);
        if (!buffer)
            dc = target;
        surface::Paint p{dc, theme, colors, r};
        if (buffer)
            GetBufferedPaintBits(buffer, &p.bits, &p.pitch);
        p.fill(r, colors.paper, 0, colors.acrylic ? 237 : 255);
        for (int i = first; i < end(); ++i) {
            int x = i % cols * cell, bottom = ((i - first) / cols + 1) * height;
            RECT title{x, bottom - footer, x + cell, bottom};
            if (float hot = items[i].highlight; hot > 0) {
                RECT chip = title;
                InflateRect(&chip, -footer / 7, -footer / 10);
                p.fill(chip, surface::mix(colors.paper, colors.highlight, hot), footer / 4,
                       colors.acrylic ? 237 : 255);
            }
            if (i == hover) {
                RECT button = closeBox(i);
                InflateRect(&button, -footer / 6, -footer / 6);
                auto bg = closeHot ? RGB(196, 55, 62) : surface::mix(colors.highlight, colors.text, .1f);
                p.fill(button, bg, footer / 3);
                p.text(button, L"\uE1B2", symbols, closeHot ? RGB(255, 255, 255) : colors.text, DT_CENTER);
                title.right -= footer;
                SelectObject(dc, font);
                const auto& name = items[i].caption.name;
                SIZE extent{};
                if (GetTextExtentPoint32W(dc, name.c_str(), int(name.size()), &extent) &&
                    extent.cx + footer * 5 / 2 <= cell)
                    title.left += footer;
            }
            InflateRect(&title, -footer / 4, 0);
            auto& caption = items[i].caption;
            p.text(title, caption.name.c_str(), font, colors.text,
                   DT_CENTER | (caption.detail.empty() ? 0 : DT_PATH_ELLIPSIS));
        }
        if (rows < totalRows()) {
            int track = height * rows - 2 * pad;
            int thumb = std::max(2 * pad, MulDiv(track, rows, totalRows()));
            int top = pad + MulDiv(track - thumb, first / cols, totalRows() - rows);
            p.fill({cell * cols - pad, top, cell * cols - 1, top + thumb}, colors.muted, pad / 2);
        }
        if (buffer) {
            if (!colors.acrylic)
                BufferedPaintSetAlpha(buffer, nullptr, 255);
            EndBufferedPaint(buffer, TRUE);
        }
        EndPaint(window, &ps);
    }
    int footer = 28;
    HFONT font{}, symbols{};
    int cell = 220, height = 155, cols = 1, hover = -1;
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE)
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCTW*)l)->lpCreateParams));
        auto s = (PreviewPanel*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!s)
            return DefWindowProcW(h, m, w, l);
        if (m == WM_ERASEBKGND)
            return 1;
        if (m == WM_PAINT) {
            s->paint(h);
            return 0;
        }
        if (s->retiring)
            return DefWindowProcW(h, m, w, l);
        if (m == WM_TIMER) {
            KillTimer(h, w);
            if (w == dismiss) {
                // WM_MOUSELEAVE from the other window may arrive after re-entry.
                POINT p{};
                GetCursorPos(&p);
                auto under = WindowFromPoint(p);
                if (under != h && under != s->source)
                    s->fade();
            } else if (w == reveal)
                s->showPeek();
            return 0;
        }
        if (m == WM_MOUSEWHEEL && s->rows < s->totalRows()) {
            s->wheel += GET_WHEEL_DELTA_WPARAM(w);
            s->scroll(s->first / s->cols - s->wheel / WHEEL_DELTA);
            s->wheel %= WHEEL_DELTA;
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(h, &p);
            RECT client{};
            GetClientRect(h, &client);
            if (PtInRect(&client, p))
                SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(p.x, p.y));
            return 0;
        }
        if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP) {
            KillTimer(h, dismiss);
            int i = s->first + GET_X_LPARAM(l) / s->cell + GET_Y_LPARAM(l) / s->height * s->cols;
            auto box = s->closeBox(i);
            bool hit =
                i >= 0 && i < int(s->items.size()) && PtInRect(&box, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (m == WM_LBUTTONDOWN) {
                s->pressed = hit && s->hover == i ? i : -1;
            } else if (m == WM_LBUTTONUP) {
                int pressed = std::exchange(s->pressed, -1);
                if (hit && pressed == i) {
                    if (s->items[i].valid())
                        PostMessageW(s->items[i].handle, WM_CLOSE, 0, 0);
                    s->close();
                } else if (pressed < 0 && !hit)
                    s->choose(i);
            } else {
                if (s->hover < 0) {
                    TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
                    TrackMouseEvent(&e);
                }
                s->select(i < int(s->items.size()) ? i : -1);
                if (hit != s->closeHot) {
                    s->closeHot = hit;
                    InvalidateRect(h, &box, FALSE);
                    if (hit) {
                        KillTimer(h, reveal);
                        s->hidePeek();
                    } else if (i == s->hover)
                        SetTimer(h, reveal, 240, nullptr);
                }
            }
            return 0;
        }
        if (m == WM_MOUSELEAVE) {
            s->pressed = -1;
            s->closeHot = false;
            s->select(-1);
            s->leave();
            return 0;
        }
        if (m == WM_KEYDOWN) {
            if (w == VK_RETURN || w == VK_SPACE) {
                s->choose(std::max(s->first, s->hover));
                return 0;
            }
            int step = w == VK_LEFT    ? -1
                       : w == VK_RIGHT ? 1
                       : w == VK_UP    ? -s->cols
                       : w == VK_DOWN  ? s->cols
                       : w == VK_TAB   ? (GetKeyState(VK_SHIFT) < 0 ? -1 : 1)
                                       : 0;
            if (step) {
                int n = int(s->items.size());
                s->closeHot = false;
                s->select(s->hover < 0 ? (step < 0 ? s->end() - 1 : s->first) : (s->hover + step + n) % n);
                return 0;
            }
        }
        if (m == WM_CLOSE || (m == WM_KEYDOWN && w == VK_ESCAPE) ||
            (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE)) {
            s->close();
            return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }

  public:
    double advance(double now) {
        if (next && now >= next)
            tick(now);
        return next ? next : 1e30;
    }
    void fade() {
        if (!h || retiring)
            return;
        if (!animate || hoverTile < 0) {
            close();
            return;
        }
        retiring = true;
        KillTimer(h, reveal);
        fadingPeek = peek != nullptr;
        SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
        schedule();
    }
    bool shown() const { return h != nullptr; }

    bool sourceIs(HWND dock) const { return h && source == dock; }
    bool returnTo(HWND dock, int index) {
        if (retiring || !sourceIs(dock) || index < 0 || index != hoverTile)
            return false;
        KillTimer(h, dismiss);
        return true;
    }
    void leave() {
        if (h && hoverTile >= 0)
            SetTimer(h, dismiss, 320, nullptr);
    }
    void close() {
        auto old = std::exchange(h, nullptr);
        if (!old)
            return;
        hidePeek();
        next = 0;
        for (auto& item : items)
            if (item.thumbnail)
                DwmUnregisterThumbnail(item.thumbnail);
        DestroyWindow(old);
        if (theme)
            CloseThemeData(theme);
        theme = nullptr;
        DeleteObject(font);
        DeleteObject(symbols);
        items.clear();
        BufferedPaintUnInit();
        PostMessageW(watch::hub, RECHECK, 0, 0);
    }
    ~PreviewPanel() { close(); }
    void open(const vector<integration::Window>& windows, RECT work, RECT anchor, int side, float dpi,
              HWND dock, int tile, bool motion, int hz) {
        close();
        if (windows.empty())
            return;
        retiring = false;
        animate = motion;
        interval = 1. / hz;
        source = dock;
        hoverTile = tile;
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"PrismPreview";
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        RegisterClassW(&wc);
        h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (motion ? WS_EX_LAYERED : 0), wc.lpszClassName,
                            L"窗口预览", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, this);
        if (!h)
            return;
        // Measure the actual DWM sources before showing the popup to avoid wide side gutters.
        float aspect = 1.1f;
        for (auto& w : windows) {
            auto& item = items.emplace_back(Item{w.h, integration::windowCaption(w)});
            if (SUCCEEDED(DwmRegisterThumbnail(h, w.h, &item.thumbnail)) &&
                SUCCEEDED(DwmQueryThumbnailSourceSize(item.thumbnail, &item.size)) && item.size.cy > 0)
                aspect = std::max(aspect, float(item.size.cx) / item.size.cy);
        }
        // Compare original names before adding a parent to duplicate folder captions.
        vector<wstring> titles;
        for (auto& item : items) {
            auto path = item.caption.detail;
            titles.push_back(item.caption.name);
            if (path.empty() || std::none_of(items.begin(), items.end(), [&](const auto& other) {
                    return &other != &item && other.caption.name == item.caption.name;
                }))
                continue;
            auto parent = fs::path(path).filename();
            if (!parent.empty() && std::none_of(items.begin(), items.end(), [&](auto& other) {
                    return &other != &item && other.caption.name == item.caption.name &&
                           fs::path(other.caption.detail).filename() == parent;
                }))
                path = parent.wstring();
            titles.back() = (fs::path(path) / item.caption.name).wstring();
        }
        for (size_t i = 0; i < items.size(); ++i)
            items[i].caption.name = std::move(titles[i]);
        int n = int(items.size());
        first = wheel = 0;
        pad = std::max(1, int(4 * dpi));
        footer = int(28 * dpi);
        int picture = int(110 * dpi) - 2 * pad;
        int gap = int(10 * dpi);
        // Keep the source icon accessible, even for a large group on a small display.
        int width = side == 2   ? work.right - anchor.right - gap
                    : side == 3 ? anchor.left - work.left - gap
                                : work.right - work.left;
        int limit = side == 0   ? anchor.top - work.top - gap
                    : side == 1 ? work.bottom - anchor.bottom - gap
                                : work.bottom - work.top;
        if (width < int(96 * dpi))
            width = work.right - work.left;
        if (limit < int(72 * dpi))
            limit = work.bottom - work.top;
        cell = std::max(1, std::min({int(224 * dpi), int(picture * aspect) + 2 * pad, width}));
        cols = std::min(n, std::max(1, width / cell));
        rows = std::min(totalRows(), std::max(1, limit / int(92 * dpi)));
        height = std::max(1, std::min(picture + footer + 2 * pad, limit / rows));
        int w = cell * cols, hgt = rows * height;
        int x = side < 2    ? (anchor.left + anchor.right - w) / 2
                : side == 2 ? anchor.right + gap
                            : anchor.left - w - gap;
        int y = side >= 2   ? (anchor.top + anchor.bottom - hgt) / 2
                : side == 0 ? anchor.top - hgt - gap
                            : anchor.bottom + gap;
        x = std::clamp(x, int(work.left), std::max(int(work.left), int(work.right) - w));
        y = std::clamp(y, int(work.top), std::max(int(work.top), int(work.bottom) - hgt));
        SetWindowPos(h, HWND_TOPMOST, x, y, w, hgt, SWP_NOACTIVATE);
        hover = pressed = -1;
        closeHot = false;
        symbols = surface::symbols(int(14 * dpi));
        footer = std::min(footer, height);
        font = CreateFontW(-int(12 * dpi), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        BufferedPaintInit();
        colors = surface::palette(3, surface::setBackdrop(h, 3));
        if (colors.dark) {
            colors.paper = RGB(35, 35, 35);
            colors.highlight = RGB(53, 53, 53);
            constexpr COLORREF border = RGB(74, 74, 74);
            colors.text = RGB(237, 237, 239);
            DwmSetWindowAttribute(h, 34, &border, sizeof border);
        }
        theme = OpenThemeData(h, L"Window");
        int round = 2;
        DwmSetWindowAttribute(h, 33, &round, sizeof round);
        placeThumbnails();
        logEvent(L"thumbnail handles " +
                 std::to_wstring(std::count_if(items.begin(), items.end(),
                                               [](auto& i) { return i.thumbnail != nullptr; })));
        opacity = animate ? 0 : 1;
        if (animate) {
            SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA);
            schedule();
        }
        ShowWindow(h, hoverTile >= 0 ? SW_SHOWNOACTIVATE : SW_SHOW);
        if (hoverTile < 0)
            SetForegroundWindow(h);
    }
};

// Keep at most one outgoing panel alive during an icon-to-icon transition.
class Preview {
    PreviewPanel panels[2];
    int active{};

  public:
    double advance(double now) { return std::min(panels[0].advance(now), panels[1].advance(now)); }
    bool shown() const { return panels[active].shown(); }
    bool sourceIs(HWND dock) const { return panels[active].sourceIs(dock); }
    bool returnTo(HWND dock, int index) { return panels[active].returnTo(dock, index); }
    void leave() { panels[active].leave(); }
    void fade() { panels[active].fade(); }
    void close() {
        for (auto& panel : panels)
            panel.close();
    }
    void open(const vector<integration::Window>& windows, RECT work, RECT anchor, int side, float dpi,
              HWND dock, int tile, bool motion, int hz) {
        if (motion && tile >= 0)
            fade();
        else
            close();
        active = 1 - active;
        panels[active].open(windows, work, anchor, side, dpi, dock, tile, motion, hz);
    }
};
