#pragma once
#include "windowing/watch.h"
#include "shell/integration.h"
#include "windowing/surface.h"
class Preview {
    HWND h = nullptr, source = nullptr, peek = nullptr;
    HTHUMBNAIL large{};
    int hoverTile = -1;
    static constexpr UINT_PTR dismiss = 1, reveal = 2;
    void hidePeek() {
        if (large)
            DwmUnregisterThumbnail(std::exchange(large, nullptr));
        if (peek)
            DestroyWindow(std::exchange(peek, nullptr));
    }
    void showPeek() {
        if (hover < 0 || hover >= int(items.size()))
            return;
        auto target = items[hover].handle;
        if (!IsWindowVisible(target) || target == GetForegroundWindow())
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
        SetLayeredWindowAttributes(peek, 0, 255, LWA_ALPHA);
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
        HTHUMBNAIL thumbnail{};
        SIZE size{};
    };
    vector<Item> items;
    surface::Palette colors{};
    HTHEME theme{};
    void select(int index) {
        if (index == hover)
            return;
        for (auto i : {hover, index})
            if (i >= 0) {
                int x = i % cols * cell, y = i / cols * height;
                RECT r{x, y, x + cell, y + height};
                InvalidateRect(h, &r, FALSE);
            }
        KillTimer(h, reveal);
        hidePeek();
        hover = index;
        if (hover >= 0)
            SetTimer(h, reveal, 240, nullptr);
    }
    void choose(int i) {
        if (i < 0 || i >= int(items.size()))
            return;
        auto target = items[i].handle;
        // Transfer focus while the chooser still owns the foreground. WM_ACTIVATE may close it.
        if (IsWindow(target))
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
        p.fill(r, colors.paper);
        for (int i = 0; i < int(items.size()); i++) {
            int x = i % cols * cell, bottom = (i / cols + 1) * height;
            RECT title{x, bottom - footer, x + cell, bottom};
            if (i == hover)
                p.fill(title, colors.highlight);
            InflateRect(&title, -footer / 4, 0);
            auto& caption = items[i].caption;
            p.text(title, caption.name.c_str(), font, colors.text,
                   DT_CENTER | (caption.detail.empty() ? 0 : DT_PATH_ELLIPSIS));
        }
        if (buffer) {
            if (!colors.acrylic)
                BufferedPaintSetAlpha(buffer, nullptr, 255);
            EndBufferedPaint(buffer, TRUE);
        }
        EndPaint(window, &ps);
    }
    int footer = 28;
    HFONT font{};
    int cell = 220, height = 155, cols = 1, hover = -1;
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE)
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCTW*)l)->lpCreateParams));
        auto s = (Preview*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!s)
            return DefWindowProcW(h, m, w, l);
        if (m == WM_ERASEBKGND)
            return 1;
        if (m == WM_PAINT) {
            s->paint(h);
            return 0;
        }
        if (m == WM_TIMER) {
            KillTimer(h, w);
            if (w == dismiss) {
                // WM_MOUSELEAVE from the other window may arrive after re-entry.
                POINT p{};
                GetCursorPos(&p);
                auto under = WindowFromPoint(p);
                if (under != h && under != s->source)
                    s->close();
            } else if (w == reveal)
                s->showPeek();
            return 0;
        }
        if (m == WM_MOUSEMOVE || m == WM_LBUTTONUP) {
            KillTimer(h, dismiss);
            int i = GET_X_LPARAM(l) / s->cell + GET_Y_LPARAM(l) / s->height * s->cols;
            if (m == WM_LBUTTONUP)
                s->choose(i);
            else {
                if (s->hover < 0) {
                    TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
                    TrackMouseEvent(&e);
                }
                s->select(i < int(s->items.size()) ? i : -1);
            }
            return 0;
        }
        if (m == WM_MOUSELEAVE) {
            s->select(-1);
            s->leave();
            return 0;
        }
        if (m == WM_KEYDOWN) {
            if (w == VK_RETURN || w == VK_SPACE) {
                s->choose(std::max(0, s->hover));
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
                s->select(s->hover < 0 ? (step < 0 ? n - 1 : 0) : (s->hover + step + n) % n);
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
    bool shown() const { return h != nullptr; }

    bool sourceIs(HWND dock) const { return h && source == dock; }
    bool returnTo(HWND dock, int index) {
        if (!sourceIs(dock) || index < 0 || index != hoverTile)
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
        for (auto& item : items)
            if (item.thumbnail)
                DwmUnregisterThumbnail(item.thumbnail);
        DestroyWindow(old);
        if (theme)
            CloseThemeData(theme);
        theme = nullptr;
        DeleteObject(font);
        items.clear();
        BufferedPaintUnInit();
        PostMessageW(watch::hub, RECHECK, 0, 0);
    }
    ~Preview() { close(); }
    void open(const vector<integration::Window>& windows, RECT work, RECT anchor, int side, float dpi,
              HWND dock = nullptr, int tile = -1) {
        close();
        if (windows.empty())
            return;
        source = dock;
        hoverTile = tile;
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"PrismPreview";
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        RegisterClassW(&wc);
        h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"窗口预览", WS_POPUP, 0, 0,
                            1, 1, nullptr, nullptr, wc.hInstance, this);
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
        // Prefer the immediate parent. Keep the path when identical parents need disambiguation.
        for (auto& item : items) {
            auto& path = item.caption.detail;
            if (path.empty())
                continue;
            auto parent = fs::path(path).filename();
            if (!parent.empty() && std::none_of(items.begin(), items.end(), [&](auto& other) {
                    return &other != &item && other.caption.name == item.caption.name &&
                           fs::path(other.caption.detail).filename() == parent;
                }))
                path = parent.wstring();
            item.caption.name = (fs::path(path) / item.caption.name).wstring();
        }
        int n = int(items.size());
        int pad = std::max(1, int(2 * dpi));
        footer = int(28 * dpi);
        int picture = int(106 * dpi);
        cell = std::min({int(224 * dpi), int(picture * aspect) + 2 * pad, int(work.right - work.left)});
        height = picture + footer + 2 * pad;
        int width = work.right - work.left, limit = work.bottom - work.top;
        cols = std::min(n, std::max(1, width / cell));
        int rows = (n + cols - 1) / cols;
        height = std::min(height, std::max(1, limit / rows));
        int w = cell * cols, hgt = rows * height;
        int gap = int(10 * dpi);
        int x = side < 2    ? (anchor.left + anchor.right - w) / 2
                : side == 2 ? anchor.right + gap
                            : anchor.left - w - gap;
        int y = side >= 2   ? (anchor.top + anchor.bottom - hgt) / 2
                : side == 0 ? anchor.top - hgt - gap
                            : anchor.bottom + gap;
        x = std::clamp(x, int(work.left), std::max(int(work.left), int(work.right) - w));
        y = std::clamp(y, int(work.top), std::max(int(work.top), int(work.bottom) - hgt));
        SetWindowPos(h, HWND_TOPMOST, x, y, w, hgt, SWP_NOACTIVATE);
        hover = -1;
        footer = std::min(footer, height);
        font = CreateFontW(-int(13 * dpi), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        BufferedPaintInit();
        colors = surface::palette(3, surface::setBackdrop(h, 3));
        if (colors.dark) {
            colors.paper = colors.acrylic ? RGB(12, 12, 14) : RGB(35, 35, 37);
            colors.highlight = RGB(56, 56, 59);
            constexpr COLORREF border = 0xfffffffe; // DWMWA_COLOR_NONE
            colors.text = RGB(250, 250, 251);
            DwmSetWindowAttribute(h, 34, &border, sizeof border);
        }
        theme = OpenThemeData(h, L"Window");
        int round = 2;
        DwmSetWindowAttribute(h, 33, &round, sizeof round);
        for (int i = 0; i < n; i++) {
            auto& item = items[i];
            auto sz = item.size;
            if (!item.thumbnail || sz.cx < 1 || sz.cy < 1 || height <= footer + 2 * pad || cell <= 2 * pad)
                continue;
            float scale = std::min(float(cell - 2 * pad) / sz.cx, float(height - footer - 2 * pad) / sz.cy);
            int a = int(sz.cx * scale), b = int(sz.cy * scale), left = (i % cols) * cell + (cell - a) / 2,
                top = (i / cols) * height + (height - footer - b) / 2;
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY;
            p.fVisible = TRUE;
            p.opacity = 255;
            p.rcDestination = {left, top, left + a, top + b};
            DwmUpdateThumbnailProperties(item.thumbnail, &p);
        }
        logEvent(L"thumbnail handles " +
                 std::to_wstring(std::count_if(items.begin(), items.end(),
                                               [](auto& i) { return i.thumbnail != nullptr; })));
        ShowWindow(h, hoverTile >= 0 ? SW_SHOWNOACTIVATE : SW_SHOW);
        if (hoverTile < 0)
            SetForegroundWindow(h);
    }
};
