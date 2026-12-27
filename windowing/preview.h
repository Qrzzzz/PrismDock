#pragma once
#include "windowing/watch.h"
#include "shell/integration.h"
#include "windowing/surface.h"
class Preview {
    HWND h = nullptr;
    struct Item {
        HWND handle;
        integration::Caption caption;
    };
    vector<Item> items;
    vector<HTHUMBNAIL> thumbs;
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
        hover = index;
    }
    void choose(int i) {
        if (i < 0 || i >= int(items.size()))
            return;
        auto target = items[i].handle;
        close();
        if (IsWindow(target))
            integration::activate(target);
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
        p.fill(r, colors.canvas);
        int u = unit;
        for (int i = 0; i < int(items.size()); i++) {
            int x = i % cols * cell, y = i / cols * height;
            RECT tile{x + u / 2, y + u / 2, x + cell - u / 2, y + height - u / 2};
            RECT part;
            if (!IntersectRect(&part, &tile, &r))
                continue;
            bool on = i == hover;
            p.fill(tile, on ? colors.accent : colors.border, u);
            int line = on ? std::max(1, u / 7) : 1;
            InflateRect(&tile, -line, -line);
            p.fill(tile, on ? colors.highlight : colors.paper, u - line);
            auto& caption = items[i].caption;
            int bottom = tile.bottom - u / 2;
            if (!caption.detail.empty() && height > 8 * u) {
                RECT detail{tile.left + u, bottom - 2 * u, tile.right - u, bottom};
                p.text(detail, caption.detail.c_str(), detailFont, colors.muted,
                       DT_CENTER | DT_PATH_ELLIPSIS);
                bottom = detail.top;
            }
            RECT title{tile.left + u, bottom - 2 * u, tile.right - u, bottom};
            p.text(title, caption.name.c_str(), font, on ? colors.accent : colors.text, DT_CENTER);
        }
        if (buffer) {
            if (!colors.acrylic)
                BufferedPaintSetAlpha(buffer, nullptr, 255);
            EndBufferedPaint(buffer, TRUE);
        }
        EndPaint(window, &ps);
    }
    int unit = 10;
    HFONT font{}, detailFont{};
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
        if (m == WM_MOUSEMOVE || m == WM_LBUTTONUP) {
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
    void close() {
        auto old = std::exchange(h, nullptr);
        if (!old)
            return;
        for (auto t : thumbs)
            DwmUnregisterThumbnail(t);
        thumbs.clear();
        DestroyWindow(old);
        if (theme)
            CloseThemeData(theme);
        theme = nullptr;
        DeleteObject(font);
        DeleteObject(detailFont);
        items.clear();
        BufferedPaintUnInit();
        PostMessageW(watch::hub, RECHECK, 0, 0);
    }
    ~Preview() { close(); }
    void open(const vector<integration::Window>& windows, RECT work, RECT dock, int side, float dpi,
              bool night) {
        close();
        if (windows.empty())
            return;
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"PrismPreview";
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        RegisterClassW(&wc);
        bool details = false;
        for (auto& w : windows) {
            items.push_back({w.h, integration::windowCaption(w)});
            details |= !items.back().caption.detail.empty();
        }
        int n = int(items.size());
        cell = std::min(int((details ? 248 : 212) * dpi), int(work.right - work.left));
        height = int((details ? 170 : 150) * dpi);
        int width = work.right - work.left, limit = work.bottom - work.top;
        cols = std::min(n, std::max(1, width / cell));
        int rows = (n + cols - 1) / cols;
        height = std::min(height, std::max(1, limit / rows));
        int w = cell * cols, hgt = rows * height;
        int x = side < 2 ? (dock.left + dock.right - w) / 2 : side == 2 ? dock.right + 6 : dock.left - w - 6;
        int y = side >= 2   ? (dock.top + dock.bottom - hgt) / 2
                : side == 0 ? dock.top - hgt - 6
                            : dock.bottom + 6;
        x = std::clamp(x, int(work.left), std::max(int(work.left), int(work.right) - w));
        y = std::clamp(y, int(work.top), std::max(int(work.top), int(work.bottom) - hgt));
        h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"窗口预览", WS_POPUP, x, y,
                            w, hgt, nullptr, nullptr, wc.hInstance, this);
        if (!h) {
            items.clear();
            return;
        }
        hover = -1;
        unit = std::max(6, int(10 * dpi));
        font = CreateFontW(-int(13 * dpi), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        detailFont = CreateFontW(-int(12 * dpi), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        BufferedPaintInit();
        int choice = night ? 3 : 2;
        colors = surface::palette(choice, surface::setBackdrop(h, choice));
        theme = OpenThemeData(h, L"Window");
        int round = 2;
        DwmSetWindowAttribute(h, 33, &round, sizeof round);
        for (int i = 0; i < n; i++) {
            HTHUMBNAIL thumb;
            if (FAILED(DwmRegisterThumbnail(h, items[i].handle, &thumb)))
                continue;
            thumbs.push_back(thumb);
            SIZE sz{};
            if (FAILED(DwmQueryThumbnailSourceSize(thumb, &sz)) || sz.cx < 1 || sz.cy < 1 ||
                height <= 6 * unit)
                continue;
            int footer = items[i].caption.detail.empty() ? 4 * unit : 6 * unit;
            if (height <= footer + 2 * unit)
                continue;
            float scale = std::min(float(cell - 3 * unit) / sz.cx, float(height - footer - 2 * unit) / sz.cy);
            int a = int(sz.cx * scale), b = int(sz.cy * scale), left = (i % cols) * cell + (cell - a) / 2,
                top = (i / cols) * height + (height - footer - b) / 2;
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY;
            p.fVisible = TRUE;
            p.opacity = 255;
            p.rcDestination = {left, top, left + a, top + b};
            DwmUpdateThumbnailProperties(thumb, &p);
        }
        logEvent(L"thumbnail handles " + std::to_wstring(thumbs.size()));
        ShowWindow(h, SW_SHOW);
        SetForegroundWindow(h);
    }
};
