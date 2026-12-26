#pragma once
#include "windowing/watch.h"
#include "shell/integration.h"
class Preview {
    HWND h = nullptr;
    vector<HWND> items;
    vector<HTHUMBNAIL> thumbs;
    int cell = 220, height = 155, cols = 1, hover = -1;
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE)
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCTW*)l)->lpCreateParams));
        auto s = (Preview*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!s)
            return DefWindowProcW(h, m, w, l);
        if (m == WM_PAINT) {
            PAINTSTRUCT paint;
            auto dc = BeginPaint(h, &paint);
            FillRect(dc, &paint.rcPaint, GetSysColorBrush(COLOR_WINDOW));
            SetBkMode(dc, TRANSPARENT);
            SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
            for (int i = 0; i < int(s->items.size()); i++) {
                int x = i % s->cols * s->cell, y = i / s->cols * s->height;
                RECT r{x + 4, y + 4, x + s->cell - 4, y + s->height - 4};
                if (i == s->hover)
                    FillRect(dc, &r, GetSysColorBrush(COLOR_HIGHLIGHT));
                SetTextColor(dc, GetSysColor(i == s->hover ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
                wchar_t title[256]{};
                GetWindowTextW(s->items[i], title, 256);
                r.top = r.bottom - 26;
                r.left += 6;
                r.right -= 6;
                DrawTextW(dc, title, -1, &r,
                          DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
            EndPaint(h, &paint);
            return 0;
        }
        if (m == WM_MOUSEMOVE || m == WM_LBUTTONUP) {
            int i = GET_X_LPARAM(l) / s->cell + GET_Y_LPARAM(l) / s->height * s->cols;
            if (m == WM_LBUTTONUP && i >= 0 && i < int(s->items.size())) {
                auto target = s->items[i];
                s->close();
                integration::activate(target);
            } else if (i != s->hover) {
                s->hover = i;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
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
        PostMessageW(watch::hub, RECHECK, 0, 0);
    }
    ~Preview() { close(); }
    void open(vector<HWND> handles, RECT work, RECT dock, int side, float dpi) {
        close();
        items = std::move(handles);
        if (items.empty())
            return;
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"PrismPreview";
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        RegisterClassW(&wc);
        int n = int(items.size());
        cell = int(212 * dpi);
        height = int(150 * dpi);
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
        if (!h)
            return;
        hover = -1;
        int round = 2;
        DwmSetWindowAttribute(h, 33, &round, sizeof round);
        for (int i = 0; i < n; i++) {
            HTHUMBNAIL thumb;
            if (FAILED(DwmRegisterThumbnail(h, items[i], &thumb)))
                continue;
            thumbs.push_back(thumb);
            SIZE sz{};
            if (FAILED(DwmQueryThumbnailSourceSize(thumb, &sz)) || sz.cx < 1 || sz.cy < 1 || height < 50)
                continue;
            float scale = std::min(float(cell - 20) / sz.cx, float(height - 44) / sz.cy);
            int a = int(sz.cx * scale), b = int(sz.cy * scale), left = (i % cols) * cell + (cell - a) / 2,
                top = (i / cols) * height + (height - 26 - b) / 2;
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
