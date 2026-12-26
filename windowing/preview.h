#pragma once
#include "windowing/watch.h"
#include "shell/integration.h"
#include <uxtheme.h>
class Preview {
    HWND h = nullptr;
    vector<HWND> items;
    vector<HTHUMBNAIL> thumbs;
    bool glass = false, dark = false;
    int unit = 10;
    HFONT font{};
    int cell = 220, height = 155, cols = 1, hover = -1;
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE)
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCTW*)l)->lpCreateParams));
        auto s = (Preview*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!s)
            return DefWindowProcW(h, m, w, l);
        if (m == WM_PAINT) {
            PAINTSTRUCT paint;
            auto target = BeginPaint(h, &paint);
            RECT client{};
            GetClientRect(h, &client);
            HDC dc{};
            auto buffer = BeginBufferedPaint(target, &client, BPBF_TOPDOWNDIB, nullptr, &dc);
            if (!buffer)
                dc = target;
            int u = s->unit;
            auto panel = s->dark ? RGB(36, 37, 40) : RGB(247, 248, 250);
            SetDCBrushColor(dc, s->glass ? RGB(0, 0, 0) : panel);
            FillRect(dc, &client, HBRUSH(GetStockObject(DC_BRUSH)));
            SetBkMode(dc, TRANSPARENT);
            SelectObject(dc, s->font);
            SelectObject(dc, GetStockObject(NULL_PEN));
            SelectObject(dc, GetStockObject(DC_BRUSH));
            for (int i = 0; i < int(s->items.size()); i++) {
                bool on = s->hover == i;
                int x = i % s->cols * s->cell, y = i / s->cols * s->height;
                RECT tile{x + u / 2, y + u / 2, x + s->cell - u / 2, y + s->height - u / 2};
                SetDCBrushColor(dc, on ? (s->dark ? RGB(41, 75, 107) : RGB(214, 233, 254)) : panel);
                RoundRect(dc, tile.left, tile.top, tile.right, tile.bottom, 2 * u, 2 * u);
                RECT r{tile.left + u, tile.bottom - 3 * u, tile.right - u, tile.bottom - u / 2};
                SetTextColor(dc, s->dark ? RGB(250, 250, 252) : RGB(31, 38, 51));
                wchar_t title[256]{};
                GetWindowTextW(s->items[i], title, 256);
                DrawTextW(dc, title, -1, &r,
                          DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
            if (buffer) {
                // GDI writes unassociated RGB. Preserve clear corners and premultiply the card fill.
                RGBQUAD* pixels = nullptr;
                int pitch = 0;
                if (s->glass && SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &pitch))) {
                    for (int y = 0; y < client.bottom; y++)
                        for (int x = 0; x < client.right; x++) {
                            auto& p = pixels[y * pitch + x];
                            if (!p.rgbRed && !p.rgbGreen && !p.rgbBlue)
                                continue;
                            if (RGB(p.rgbRed, p.rgbGreen, p.rgbBlue) == panel) {
                                p.rgbRed = p.rgbRed * 3 / 5;
                                p.rgbGreen = p.rgbGreen * 3 / 5;
                                p.rgbBlue = p.rgbBlue * 3 / 5;
                                p.rgbReserved = 153;
                            } else
                                p.rgbReserved = 255;
                        }
                }
                EndBufferedPaint(buffer, TRUE);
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
        DeleteObject(font);
        BufferedPaintUnInit();
        PostMessageW(watch::hub, RECHECK, 0, 0);
    }
    ~Preview() { close(); }
    void open(vector<HWND> handles, RECT work, RECT dock, int side, float dpi, bool night) {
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
        dark = night;
        unit = std::max(6, int(10 * dpi));
        font = CreateFontW(-int(13 * dpi), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        BufferedPaintInit();
        BOOL useDark = dark;
        DwmSetWindowAttribute(h, 20, &useDark, sizeof useDark);
        int type = 3; // DWMSBT_TRANSIENTWINDOW
        MARGINS frame{-1, -1, -1, -1};
        glass = SUCCEEDED(DwmSetWindowAttribute(h, 38, &type, sizeof type)) &&
                SUCCEEDED(DwmExtendFrameIntoClientArea(h, &frame));
        int round = 2;
        DwmSetWindowAttribute(h, 33, &round, sizeof round);
        for (int i = 0; i < n; i++) {
            HTHUMBNAIL thumb;
            if (FAILED(DwmRegisterThumbnail(h, items[i], &thumb)))
                continue;
            thumbs.push_back(thumb);
            SIZE sz{};
            if (FAILED(DwmQueryThumbnailSourceSize(thumb, &sz)) || sz.cx < 1 || sz.cy < 1 ||
                height <= 6 * unit)
                continue;
            float scale = std::min(float(cell - 3 * unit) / sz.cx, float(height - 6 * unit) / sz.cy);
            int a = int(sz.cx * scale), b = int(sz.cy * scale), left = (i % cols) * cell + (cell - a) / 2,
                top = (i / cols) * height + (height - 4 * unit - b) / 2;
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
