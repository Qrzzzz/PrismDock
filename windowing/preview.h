#pragma once
#include "windowing/watch.h"
#include "shell/integration.h"
#include "windowing/surface.h"
struct PreviewOptions {
    bool peek, middleClose;
};
class PreviewPanel {
    HWND h = nullptr, source = nullptr, peek = nullptr;
    HTHUMBNAIL large{};
    int hoverTile = -1, pressed = -1, middlePressed = -1;
    bool closeHot{};
    PreviewOptions options{};
    int first{}, rows{}, pad{}, wheel{};
    int totalRows() const { return (int(items.size()) + cols - 1) / cols; }
    int end() const { return std::min(int(items.size()), first + rows * cols); }
    int buttonSize{};
    RECT tileRect(int index) const {
        auto size = items[index].size;
        int w = cell - 2 * pad, b = height - 2 * pad;
        if (size.cx > 0 && size.cy > 0) {
            // Fit each source independently so differently shaped windows share no letterbox.
            w = std::min(w, std::max(4 * buttonSize, MulDiv(b, size.cx, size.cy)));
            b = std::min(b, std::max(2 * buttonSize, MulDiv(w, size.cy, size.cx)));
        }
        int x = index % cols * cell + (cell - w) / 2;
        int y = (index - first) / cols * height + (height - b) / 2;
        return {x, y, x + w, y + b};
    }
    RECT closeBox(int index) const {
        auto r = tileRect(index);
        r.right -= pad / 2;
        r.top += pad / 2;
        r.left = r.right - buttonSize;
        r.bottom = r.top + buttonSize;
        return r;
    }
    int thumbnailAt(POINT p) const {
        if (p.x < 0 || p.y < 0 || p.x >= canvas.cx || p.y >= canvas.cy)
            return -1;
        int i = first + p.x / cell + p.y / height * cols;
        if (i >= end())
            return -1;
        auto r = tileRect(i);
        return PtInRect(&r, p) ? i : -1;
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
        if (!options.peek || middlePressed >= 0 || closeHot || hover < 0 || hover >= int(items.size()))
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
        float highlight{}, closeHeat{};
    };
    vector<Item> items;
    // DWM composites live thumbnails above the host's client pixels. Keep captions in
    // one click-through owned layer and reuse its pixels throughout the panel fade.
    HWND overlay{};
    HDC dc{};
    HBITMAP bitmap{};
    RGBQUAD* pixels{};
    SIZE canvas{};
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
        bool redraw = step(opacity, !retiring, retiring ? .10f : .12f);
        if (redraw)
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
            auto& item = items[i];
            bool changed = step(item.highlight, i == hover, .095f);
            bool button = step(item.closeHeat, i == hover && closeHot, .085f);
            if (changed || button) {
                drawTile(i);
                redraw = true;
            }
        }
        if (redraw)
            present();
        next = more ? (now - next < interval * .25 ? next : now) + interval : 0;
    }
    void placeThumbnails() {
        auto region = CreateRectRgn(0, 0, 0, 0);
        std::fill_n(pixels, canvas.cx * canvas.cy, RGBQUAD{});
        for (int i = first; i < end(); ++i) {
            auto r = tileRect(i);
            auto tile = CreateRectRgnIndirect(&r);
            CombineRgn(region, region, tile, RGN_OR);
            DeleteObject(tile);
            surface::Paint paint{dc, theme, colors, {0, 0, canvas.cx, canvas.cy}, pixels, int(canvas.cx)};
            for (int d = pad; d > 0; --d) {
                auto shadow = r;
                InflateRect(&shadow, d, d);
                float t = 1.f - float(d) / pad;
                paint.fill(shadow, RGB(0, 0, 0), d, int(78 * t * t));
            }
            drawTile(i);
        }
        if (!SetWindowRgn(h, region, TRUE))
            DeleteObject(region);
        for (int i = 0; i < int(items.size()); i++) {
            auto& item = items[i];
            auto sz = item.size;
            if (!item.thumbnail || sz.cx < 1 || sz.cy < 1)
                continue;
            if (i < first || i >= end()) {
                DWM_THUMBNAIL_PROPERTIES hidden{};
                hidden.dwFlags = DWM_TNP_VISIBLE;
                DwmUpdateThumbnailProperties(item.thumbnail, &hidden);
                continue;
            }
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE;
            p.fVisible = TRUE;
            p.rcDestination = tileRect(i);
            // Only unusually tall or panoramic sources need cropping to leave room for the title.
            int w = p.rcDestination.right - p.rcDestination.left;
            int b = p.rcDestination.bottom - p.rcDestination.top;
            int sw = std::min<int>(sz.cx, MulDiv(sz.cy, w, b));
            int sh = std::min<int>(sz.cy, MulDiv(sz.cx, b, w));
            int left = (sz.cx - sw) / 2;
            p.rcSource = {left, 0, left + sw, sh};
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
            items[hover].highlight = items[hover].closeHeat = 0;
        hover = pressed = -1;
        closeHot = false;
        first = offset;
        placeThumbnails();
        present();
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
        if (options.peek && hover >= 0 && middlePressed < 0)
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
    void closeWindow(int i) {
        if (items[i].valid())
            PostMessageW(items[i].handle, WM_CLOSE, 0, 0);
        close();
    }
    void drawTile(int i) {
        const auto& item = items[i];
        surface::Paint p{dc, theme, colors, {0, 0, canvas.cx, canvas.cy}, pixels, int(canvas.cx)};
        auto tile = tileRect(i);
        int w = tile.right - tile.left, b = tile.bottom - tile.top;
        int fade = std::min(b, buttonSize * 9 / 4);
        for (int y = 0; y < b; ++y) {
            int edge = std::min(y, b - 1 - y);
            float t = std::clamp(1.f - (b - y - .5f) / fade, 0.f, 1.f);
            int a = int(246 * t * t * (3 - 2 * t));
            auto row = pixels + (tile.top + y) * canvas.cx + tile.left;
            RGBQUAD shade{BYTE(a * 17 / 255), BYTE(a * 11 / 255), BYTE(a * 8 / 255), BYTE(a)};
            std::fill(row, row + w, shade);
            int shine = int((y < b / 2 ? 44 : 25) + 84 * item.highlight);
            RGBQUAD rim{BYTE(shine), BYTE(shine), BYTE(shine), BYTE(a + (255 - a) * shine / 255)};
            if (!edge)
                std::fill(row, row + w, rim);
            else
                row[0] = row[w - 1] = rim;
        }
        RECT title{tile.left + 2 * pad, tile.bottom - buttonSize - pad, tile.right - 2 * pad,
                   tile.bottom - pad};
        p.text(title, item.caption.name.c_str(), font, RGB(252, 252, 253),
               DT_CENTER | (item.caption.detail.empty() ? 0 : DT_PATH_ELLIPSIS));
        if (item.highlight > 0)
            drawClose(p, i, tile);
    }
    void drawClose(surface::Paint& p, int i, RECT tile) {
        const auto& item = items[i];
        // Feather the corner around the glyph so it stays legible on white window chrome.
        auto button = closeBox(i);
        int cx = (button.left + button.right) / 2, cy = (button.top + button.bottom) / 2;
        int reach = buttonSize;
        int left = std::max<int>(tile.left + 1, cx - reach);
        int bottom = std::min<int>(tile.bottom - 1, cy + reach);
        float strength = .69f + .25f * item.closeHeat;
        auto tint = surface::mix(RGB(5, 10, 18), RGB(208, 38, 55), item.closeHeat);
        for (int y = tile.top + 1; y < bottom; ++y) {
            float dy = float(std::max(0, y - cy)) / reach;
            for (int x = left; x < tile.right - 1; ++x) {
                float dx = float(std::min(0, x - cx)) / reach;
                float weight = 1.f - dx * dx - dy * dy;
                if (weight <= 0)
                    continue;
                float alpha = strength * weight * weight;
                auto& q = pixels[y * canvas.cx + x];
                q = {BYTE(q.rgbBlue * (1 - alpha) + GetBValue(tint) * alpha),
                     BYTE(q.rgbGreen * (1 - alpha) + GetGValue(tint) * alpha),
                     BYTE(q.rgbRed * (1 - alpha) + GetRValue(tint) * alpha),
                     BYTE(q.rgbReserved * (1 - alpha) + 255 * alpha)};
            }
        }
        p.text(button, L"\uE1B2", symbols, RGB(255, 255, 255), DT_CENTER);
        if (item.highlight < 1) {
            GdiFlush();
            for (int y = tile.top + 1; y < bottom; ++y)
                for (int x = left; x < tile.right - 1; ++x) {
                    auto& q = pixels[y * canvas.cx + x];
                    q = {BYTE(q.rgbBlue * item.highlight), BYTE(q.rgbGreen * item.highlight),
                         BYTE(q.rgbRed * item.highlight), BYTE(q.rgbReserved * item.highlight)};
                }
        }
    }
    void present() {
        if (rows < totalRows()) {
            int track = canvas.cy - 2 * pad;
            int thumb = std::max(2 * pad, MulDiv(track, rows, totalRows()));
            int top = pad + MulDiv(track - thumb, first / cols, totalRows() - rows);
            surface::Paint p{dc, theme, colors, {0, 0, canvas.cx, canvas.cy}, pixels, int(canvas.cx)};
            p.fill({canvas.cx - pad / 2, top, canvas.cx - 1, top + thumb}, RGB(255, 255, 255), pad / 4, 186);
        }
        RECT rect{};
        GetWindowRect(h, &rect);
        POINT dest{rect.left, rect.top}, origin{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, BYTE(opacity * 255), AC_SRC_ALPHA};
        UpdateLayeredWindow(overlay, nullptr, &dest, &canvas, dc, &origin, 0, &blend, ULW_ALPHA);
    }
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
            PAINTSTRUCT ps{};
            auto target = BeginPaint(h, &ps);
            FillRect(target, &ps.rcPaint, HBRUSH(GetStockObject(BLACK_BRUSH)));
            EndPaint(h, &ps);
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
        if (m == WM_CAPTURECHANGED)
            s->middlePressed = -1;
        if (m == WM_MBUTTONDOWN || m == WM_MBUTTONUP) {
            if (!s->options.middleClose)
                return 0;
            int i = s->thumbnailAt({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (m == WM_MBUTTONDOWN && i >= 0) {
                s->middlePressed = i;
                KillTimer(h, dismiss);
                KillTimer(h, reveal);
                s->hidePeek();
                SetCapture(h);
            } else if (m == WM_MBUTTONUP && s->middlePressed >= 0) {
                int pressed = std::exchange(s->middlePressed, -1);
                ReleaseCapture();
                if (pressed == i)
                    s->closeWindow(i);
                else
                    s->leave();
            }
            return 0;
        }
        if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP) {
            KillTimer(h, dismiss);
            int i = s->first + GET_X_LPARAM(l) / s->cell + GET_Y_LPARAM(l) / s->height * s->cols;
            if (i < s->first || i >= s->end())
                return 0;
            auto box = s->closeBox(i);
            bool hit = PtInRect(&box, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (m == WM_LBUTTONDOWN) {
                s->pressed = hit && s->hover == i ? i : -1;
            } else if (m == WM_LBUTTONUP) {
                int pressed = std::exchange(s->pressed, -1);
                if (hit && pressed == i)
                    s->closeWindow(i);
                else if (pressed < 0 && !hit)
                    s->choose(i);
            } else {
                if (s->hover < 0) {
                    TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
                    TrackMouseEvent(&e);
                }
                s->select(i < int(s->items.size()) ? i : -1);
                if (hit != s->closeHot) {
                    s->closeHot = hit;
                    if (s->animate)
                        s->schedule();
                    else
                        s->tick(seconds(), true);
                    if (hit) {
                        KillTimer(h, reveal);
                        s->hidePeek();
                    } else if (i == s->hover && s->options.peek && s->middlePressed < 0)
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
        if (GetCapture() == h)
            ReleaseCapture();
        retiring = true;
        KillTimer(h, reveal);
        fadingPeek = peek != nullptr;
        SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
        schedule();
    }
    bool shown() const { return h != nullptr; }

    bool sourceIs(HWND dock) const { return h && source == dock; }
    HWND dropWindow(POINT p) const {
        RECT r{};
        if (!h || !GetWindowRect(h, &r) || !PtInRect(&r, p))
            return nullptr;
        int i = first + (p.x - r.left) / cell + (p.y - r.top) / height * cols;
        return i >= first && i < end() && items[i].valid() ? items[i].handle : nullptr;
    }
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
        overlay = nullptr;
        if (dc)
            DeleteDC(std::exchange(dc, nullptr));
        if (bitmap)
            DeleteObject(std::exchange(bitmap, nullptr));
        if (theme)
            CloseThemeData(theme);
        theme = nullptr;
        DeleteObject(font);
        DeleteObject(symbols);
        items.clear();
        PostMessageW(watch::hub, RECHECK, 0, 0);
    }
    ~PreviewPanel() { close(); }
    void open(const vector<integration::Window>& windows, RECT work, RECT anchor, int side, float dpi,
              HWND dock, int tile, bool motion, int hz, PreviewOptions controls) {
        close();
        if (windows.empty())
            return;
        retiring = false;
        animate = motion;
        options = controls;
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
                            i18n::tr(L"窗口预览"), WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, this);
        if (!h)
            return;
        // Measure the actual DWM sources before showing the popup to avoid wide side gutters.
        float aspect = 0;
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
        pad = std::max(2, int(5 * dpi));
        buttonSize = int(25 * dpi);
        if (!aspect)
            aspect = 1.5f;
        int picture = int(119 * dpi);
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
        int pictureWidth = std::clamp(int(picture * aspect), int(112 * dpi), int(224 * dpi));
        picture = std::min(picture, std::max(int(86 * dpi), int(pictureWidth / aspect)));
        cell = std::min(pictureWidth + 2 * pad, width);
        cols = std::min(n, std::max(1, width / cell));
        rows = std::min(totalRows(), std::max(1, limit / int(92 * dpi)));
        height = std::max(1, std::min(picture + 2 * pad, limit / rows));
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
        hover = pressed = middlePressed = -1;
        closeHot = false;
        symbols = surface::symbols(int(14 * dpi));
        font = CreateFontW(-int(12 * dpi), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           ANTIALIASED_QUALITY, 0, i18n::fontFace());
        theme = OpenThemeData(h, L"Window");
        canvas = {w, hgt};
        overlay =
            CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW,
                            L"STATIC", nullptr, WS_POPUP, x, y, w, hgt, h, nullptr, wc.hInstance, nullptr);
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO info{{sizeof(BITMAPINFOHEADER), w, -hgt, 1, 32, BI_RGB}};
        void* bits{};
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!overlay || !dc || !bitmap) {
            close();
            return;
        }
        pixels = static_cast<RGBQUAD*>(bits);
        SelectObject(dc, bitmap);
        placeThumbnails();
        logEvent(L"thumbnail handles " +
                 std::to_wstring(std::count_if(items.begin(), items.end(),
                                               [](auto& i) { return i.thumbnail != nullptr; })));
        opacity = animate ? 0 : 1;
        if (animate) {
            SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA);
            schedule();
        }
        present();
        ShowWindow(h, hoverTile >= 0 ? SW_SHOWNOACTIVATE : SW_SHOW);
        ShowWindow(overlay, SW_SHOWNOACTIVATE);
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
    HWND dropWindow(POINT p) const { return panels[active].dropWindow(p); }
    bool sourceIs(HWND dock) const { return panels[active].sourceIs(dock); }
    bool returnTo(HWND dock, int index) { return panels[active].returnTo(dock, index); }
    void leave() { panels[active].leave(); }
    void fade() { panels[active].fade(); }
    void close() {
        for (auto& panel : panels)
            panel.close();
    }
    void open(const vector<integration::Window>& windows, RECT work, RECT anchor, int side, float dpi,
              HWND dock, int tile, bool motion, int hz, PreviewOptions controls) {
        if (motion && tile >= 0)
            fade();
        else
            close();
        active = 1 - active;
        panels[active].open(windows, work, anchor, side, dpi, dock, tile, motion, hz, controls);
    }
};
