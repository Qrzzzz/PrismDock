#include "folder_stack.h"
#include "windowing/surface.h"
#include <commctrl.h>

namespace {
constexpr int explore = -2;

const wchar_t* emptyCaption(bool loading, bool unreadable) {
    if (loading)
        return L"正在读取文件夹…";
    return unreadable ? L"无法读取文件夹" : L"此文件夹为空";
}

RECT centered(int x, int y, int w, int h) {
    return {x - w / 2, y - h / 2, x - w / 2 + w, y - h / 2 + h};
}

void include(RECT& bounds, RECT part) {
    UnionRect(&bounds, &bounds, &part);
}

template <size_t N>
void stroke(HDC dc, COLORREF color, int width, const POINT (&points)[N]) {
    auto pen = CreatePen(PS_SOLID, width, color);
    auto previous = SelectObject(dc, pen);
    Polyline(dc, points, N);
    SelectObject(dc, previous);
    DeleteObject(pen);
}

void opaque(RGBQUAD* bits, int pitch, RECT box) {
    GdiFlush();
    for (int y = box.top; y < box.bottom; ++y)
        for (int x = box.left; x < box.right; ++x)
            bits[y * pitch + x].rgbReserved = 255;
}

integration::Icon typeIcon(const wstring& name, DWORD attributes) {
    SHFILEINFOW info{};
    if (!SHGetFileInfoW(name.c_str(), attributes, &info, sizeof info,
                        SHGFI_USEFILEATTRIBUTES | SHGFI_ICON | SHGFI_LARGEICON))
        return {};
    auto icon = std::make_shared<integration::Asset>();
    icon->image = info.hIcon;
    return icon;
}
} // namespace

struct FolderStack::Job {
    UINT_PTR generation{};
    std::atomic<bool> canceled{};
    std::mutex lock;
    vector<Entry> entries;
    bool unreadable{};
};

void FolderStack::enumerate(std::shared_ptr<Job> job, fs::path folder, int limit, HWND target) {
    struct File {
        wstring name;
        FILETIME modified;
        DWORD attributes;
    };
    vector<File> newest;
    WIN32_FIND_DATAW data{};
    auto find = FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                 nullptr, 0);
    DWORD error = find == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    bool inaccessible = error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND && error != ERROR_NO_MORE_FILES;
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (job->canceled)
                break;
            if ((data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) ||
                !wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L".."))
                continue;
            File file{data.cFileName, data.ftLastWriteTime, data.dwFileAttributes};
            auto before = std::lower_bound(newest.begin(), newest.end(), file, [](const File& a, const File& b) {
                int time = CompareFileTime(&a.modified, &b.modified);
                if (time)
                    return time > 0;
                int order = CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE);
                return order == CSTR_EQUAL ? a.name < b.name : order == CSTR_LESS_THAN;
            });
            if (int(newest.size()) < limit || before != newest.end()) {
                newest.insert(before, std::move(file));
                if (int(newest.size()) > limit)
                    newest.pop_back();
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    if (job->canceled)
        return;
    auto com = OleInitialize(nullptr);
    vector<Entry> entries;
    for (auto& file : newest)
        entries.push_back({file.name, typeIcon(file.name, file.attributes)});
    {
        std::lock_guard lock(job->lock);
        job->entries = std::move(entries);
        job->unreadable = inaccessible;
    }
    PostMessageW(target, ready, job->generation, 0);
    if (SUCCEEDED(com)) {
        for (size_t i = 0; i < newest.size() && !job->canceled; ++i) {
            auto image = integration::fileThumbnail(folder / newest[i].name);
            if (image && !job->canceled) {
                {
                    std::lock_guard lock(job->lock);
                    job->entries[i].icon = std::move(image);
                }
                PostMessageW(target, ready, job->generation, 0);
            }
        }
        OleUninitialize();
    }
}

bool FolderStack::arrange() {
    int margin = px(10), gap = px(9), thumbnail = px(54), button = px(44);
    int width = work.right - work.left;
    int label = vertical() ? px(146) : std::min(px(258), width / 2);
    int stride = vertical() ? px(153) : px(66);
    int center = vertical() ? (anchor.top + anchor.bottom) / 2 : (anchor.left + anchor.right) / 2;
    int start = (side == 0 ? anchor.top : side == 1 ? anchor.bottom : side == 2 ? anchor.right : anchor.left);
    int count = std::max(1, int(entries.size()));
    bool namesLeft = !vertical() &&
                     (center - work.left >= label + thumbnail / 2 + gap || center * 2 >= work.left + work.right);
    int curveDirection = vertical() ? (center * 2 > work.top + work.bottom ? -1 : 1) : (namesLeft ? 1 : -1);
    auto oldFont = SelectObject(dc, font);
    auto cell = [&](int i, bool top, const wchar_t* text) {
        int size = top ? button : thumbnail;
        SIZE extent{};
        GetTextExtentPoint32W(dc, text, int(wcslen(text)), &extent);
        int captionWidth = std::min(label, int(extent.cx) + px(26));
        float position = float(i) / std::max(2, count);
        int across = center + curveDirection * px(32 * position * position);
        int distance = gap + (vertical() ? label : thumbnail) / 2 + i * stride;
        int along = start + inward() * distance;
        Cell result;
        if (vertical()) {
            int y = std::clamp(across, int(work.top) + margin + size / 2,
                               std::max(int(work.top) + margin + size / 2,
                                        int(work.bottom) - margin - size / 2 - px(37)));
            result.picture = centered(along, y, size, size);
            result.caption = centered(along, result.picture.bottom + px(19), captionWidth, px(28));
        } else {
            int left = work.left + margin + size / 2 + (namesLeft ? label + gap : 0);
            int right = work.right - margin - size / 2 - (namesLeft ? 0 : label + gap);
            int x = std::clamp(across, left, std::max(left, right));
            result.picture = centered(x, along, size, size);
            int captionX = namesLeft ? result.picture.left - gap - captionWidth / 2
                                     : result.picture.right + gap + captionWidth / 2;
            result.caption = centered(captionX, along, captionWidth, px(top ? 31 : 34));
        }
        return result;
    };
    cells.clear();
    RECT bounds{};
    for (int i = 0; i < count; ++i) {
        auto text = entries.empty() ? emptyCaption(loading, unreadable) : entries[i].name.c_str();
        const auto& row = cells.emplace_back(cell(i, false, text));
        if (!entries.empty())
            include(bounds, row.picture);
        include(bounds, row.caption);
    }
    explorer = cell(count, true, L"在资源管理器中打开");
    SelectObject(dc, oldFont);
    include(bounds, explorer.picture);
    include(bounds, explorer.caption);
    InflateRect(&bounds, px(8), px(8));
    auto translate = [&](Cell& part) {
        OffsetRect(&part.picture, -bounds.left, -bounds.top);
        OffsetRect(&part.caption, -bounds.left, -bounds.top);
    };
    for (auto& part : cells)
        translate(part);
    translate(explorer);
    if (bitmap && bounds.right - bounds.left == frame.right - frame.left &&
        bounds.bottom - bounds.top == frame.bottom - frame.top) {
        frame = bounds;
        return true;
    }
    frame = bounds;
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), bounds.right - bounds.left, bounds.top - bounds.bottom,
                    1, 32, BI_RGB}};
    void* pixels = nullptr;
    auto next = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!next)
        return false;
    SelectObject(dc, next);
    if (bitmap)
        DeleteObject(bitmap);
    bitmap = next;
    bits = static_cast<RGBQUAD*>(pixels);
    return true;
}

void FolderStack::render() {
    RECT clip{0, 0, frame.right - frame.left, frame.bottom - frame.top};
    std::fill_n(bits, size_t(clip.right) * clip.bottom, RGBQUAD{});
    auto colors = surface::palette(1, false);
    surface::Paint paint{dc, theme, colors, clip, bits, int(clip.right)};
    constexpr auto accent = RGB(138, 195, 255);
    constexpr auto ink = RGB(241, 246, 253);
    auto plate = [&](RECT rectangle, int radius, COLORREF fill, bool highlighted) {
        for (int i = px(6); i > 0; --i) {
            auto shadow = rectangle;
            InflateRect(&shadow, i, i);
            OffsetRect(&shadow, 0, px(2));
            paint.fill(shadow, RGB(6, 10, 19), radius + i, 52 - 40 * i / px(6));
        }
        paint.fill(rectangle, highlighted ? accent : RGB(77, 93, 117), radius);
        InflateRect(&rectangle, -1, -1);
        paint.fill(rectangle, fill, radius - 1);
    };
    auto caption = [&](RECT r, const wchar_t* text, bool highlighted) {
        plate(r, (r.bottom - r.top) / 2, highlighted ? RGB(44, 62, 85) : RGB(29, 37, 52),
              highlighted);
        InflateRect(&r, -px(12), -px(3));
        paint.text(r, text, font, ink, vertical() ? DT_CENTER : DT_LEFT);
        if (!theme)
            opaque(bits, clip.right, r);
    };
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        auto r = cells[i].picture;
        bool selected = hot == int(i);
        plate(r, px(11), selected ? RGB(51, 70, 96) : RGB(39, 51, 72), selected);
        if (entry.icon && entry.icon->image) {
            auto size = entry.icon->artwork;
            int w = px(42), h = w;
            if (size.cx > 0 && size.cy > 0) {
                if (size.cx > size.cy)
                    h = std::max(1, MulDiv(w, size.cy, size.cx));
                else
                    w = std::max(1, MulDiv(h, size.cx, size.cy));
            }
            auto picture = centered((r.left + r.right) / 2, (r.top + r.bottom) / 2, w, h);
            DrawIconEx(dc, picture.left, picture.top, entry.icon->image, w, h, 0, nullptr, DI_NORMAL);
            opaque(bits, clip.right, picture);
        }
        caption(cells[i].caption, entry.name.c_str(), selected);
    }
    if (entries.empty())
        caption(cells.front().caption, emptyCaption(loading, unreadable), false);
    auto r = explorer.picture;
    bool selected = hot == explore;
    plate(r, (r.right - r.left) / 2, selected ? RGB(51, 81, 113) : RGB(42, 60, 85), selected);
    int x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2, d = px(8);
    POINT diagonal[] = {{x - d, y + d}, {x + d, y - d}, {x + d, y + px(1)}};
    POINT tip[] = {{x - px(1), y - d}, {x + d, y - d}};
    stroke(dc, accent, px(2), diagonal);
    stroke(dc, accent, px(2), tip);
    opaque(bits, clip.right, centered(x, y, px(21), px(21)));
    caption(explorer.caption, L"在资源管理器中打开", selected);
    present();
}

void FolderStack::present() {
    int travel = inward() * px(8 * (1.f - opacity));
    POINT dest{frame.left - (vertical() ? travel : 0), frame.top - (vertical() ? 0 : travel)}, origin{};
    SIZE size{frame.right - frame.left, frame.bottom - frame.top};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, BYTE(std::round(opacity * 255)), AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, &dest, &size, dc, &origin, 0, &blend, ULW_ALPHA);
}

void FolderStack::animate() {
    double now = seconds();
    float step = float((now - lastFrame) / (retiring ? .13 : .18));
    lastFrame = now;
    opacity = std::clamp(opacity + (retiring ? -step : step), 0.f, 1.f);
    if (retiring && !opacity)
        close();
    else {
        present();
        if (opacity == 1.f)
            KillTimer(window, frameTimer);
    }
}

void FolderStack::refreshItems(UINT_PTR generation) {
    if (!shown() || !job || job->generation != generation)
        return;
    bool first = loading;
    {
        std::lock_guard lock(job->lock);
        entries = job->entries;
        unreadable = job->unreadable;
    }
    loading = false;
    if (first) {
        if (!arrange()) {
            close();
            return;
        }
        setTooltip();
        if (motion) {
            opacity = std::min(opacity, .55f);
            lastFrame = seconds();
            SetTimer(window, frameTimer, 15, nullptr);
        }
    }
    render();
}

void FolderStack::setTooltip() {
    tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX,
                              0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!tooltip)
        return;
    SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, px(360));
    auto previous = SelectObject(dc, font);
    for (size_t i = 0; i < entries.size(); ++i) {
        auto& name = entries[i].name;
        SIZE extent{};
        GetTextExtentPoint32W(dc, name.c_str(), int(name.size()), &extent);
        if (extent.cx <= cells[i].caption.right - cells[i].caption.left - px(24))
            continue;
        TOOLINFOW tool{sizeof tool, TTF_SUBCLASS, window, i + 1, cells[i].caption};
        tool.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, LPARAM(&tool));
    }
    SelectObject(dc, previous);
}

int FolderStack::hit(POINT p) const {
    if (PtInRect(&explorer.picture, p) || PtInRect(&explorer.caption, p))
        return explore;
    for (size_t i = 0; i < entries.size(); ++i)
        if (PtInRect(&cells[i].picture, p) || PtInRect(&cells[i].caption, p))
            return int(i);
    return -1;
}

void FolderStack::activate(int index) {
    auto path = index == explore ? folder : folder / entries[index].name;
    dismiss();
    if (index == explore &&
        INT_PTR(ShellExecuteW(hub, L"explore", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32)
        return;
    openPath(path);
}

LRESULT CALLBACK FolderStack::proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto self = reinterpret_cast<FolderStack*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self || hwnd != self->window)
        return DefWindowProcW(hwnd, msg, w, l);
    POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (msg) {
    case ready:
        self->refreshItems(w);
        return 0;
    case WM_TIMER:
        self->animate();
        return 0;
    case WM_NCHITTEST:
        ScreenToClient(hwnd, &p);
        return self->retiring || self->hit(p) == -1 ? HTTRANSPARENT : HTCLIENT;
    case WM_MOUSEMOVE: {
        if (!self->tracking) {
            TRACKMOUSEEVENT event{sizeof event, TME_LEAVE, hwnd, 0};
            self->tracking = TrackMouseEvent(&event) != FALSE;
        }
        int index = self->hit(p);
        if (std::exchange(self->hot, index) != index)
            self->render();
        return 0;
    }
    case WM_MOUSELEAVE:
        self->tracking = false;
        if (std::exchange(self->hot, -1) != -1)
            self->render();
        return 0;
    case WM_LBUTTONDOWN:
        self->pressed = self->hit(p);
        return 0;
    case WM_LBUTTONUP: {
        int index = self->hit(p);
        if (std::exchange(self->pressed, -1) == index && index != -1)
            self->activate(index);
        return 0;
    }
    case WM_NOTIFY: {
        auto* tip = reinterpret_cast<NMTTDISPINFOW*>(l);
        if (tip->hdr.hwndFrom == self->tooltip && tip->hdr.code == TTN_GETDISPINFOW &&
            tip->hdr.idFrom >= 1 && tip->hdr.idFrom <= self->entries.size())
            tip->lpszText = self->entries[tip->hdr.idFrom - 1].name.data();
        break;
    }
    case WM_KEYDOWN:
        if (w != VK_ESCAPE)
            break;
        [[fallthrough]];
    case WM_CLOSE:
        self->dismiss();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE)
            self->dismiss();
        break;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

void FolderStack::notifyDock() const {
    PostMessageW(source, changed, 0, 0);
    PostMessageW(hub, RECHECK, 0, 0);
}

bool FolderStack::open(HWND dock, HWND controller, int index, fs::path path, RECT workArea, RECT iconAnchor,
                       int dockSide, float scale, bool animated, std::function<void(const fs::path&)> launch) {
    close();
    dpi = scale;
    side = dockSide;
    work = workArea;
    anchor = iconAnchor;
    int room = side == 0 ? anchor.top - work.top : side == 1 ? work.bottom - anchor.bottom :
               side == 2 ? work.right - anchor.right : anchor.left - work.left;
    limit = std::clamp((room - px(vertical() ? 153 : 69)) / px(vertical() ? 153 : 66), 0, maxEntries);
    if (!limit)
        return false;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"PrismDock.FolderStack";
    cls.lpfnWndProc = proc;
    cls.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassW(&cls);
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, cls.lpszClassName,
                             L"文件夹快速浏览", WS_POPUP, 0, 0, 1, 1, controller, nullptr, cls.hInstance, this);
    if (!window)
        return false;
    source = dock;
    hub = controller;
    tile = index;
    folder = std::move(path);
    openPath = std::move(launch);
    motion = animated;
    loading = true;
    dc = CreateCompatibleDC(nullptr);
    font = CreateFontW(-px(13), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Microsoft YaHei UI");
    theme = OpenThemeData(window, L"Window");
    if (!dc || !arrange()) {
        close();
        return false;
    }
    opacity = motion ? .08f : 1.f;
    render();
    static UINT_PTR generation = 0;
    job = std::make_shared<Job>();
    job->generation = ++generation;
    std::thread(enumerate, job, folder, limit, window).detach();
    if (motion) {
        lastFrame = seconds();
        SetTimer(window, frameTimer, 15, nullptr);
    }
    ShowWindow(window, SW_SHOW);
    if (shown()) {
        SetForegroundWindow(window);
        notifyDock();
    }
    return true;
}

void FolderStack::outsideClick(POINT p) {
    if (!shown())
        return;
    auto under = WindowFromPoint(p);
    if (under == source)
        return;
    ScreenToClient(window, &p);
    if (under != window || hit(p) == -1)
        dismiss();
}

void FolderStack::dismiss() {
    if (!shown())
        return;
    if (!motion) {
        close();
        return;
    }
    retiring = true;
    if (job)
        job->canceled = true;
    if (tooltip)
        DestroyWindow(std::exchange(tooltip, nullptr));
    SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    lastFrame = seconds();
    SetTimer(window, frameTimer, 15, nullptr);
    notifyDock();
}

void FolderStack::close() {
    auto old = std::exchange(window, nullptr);
    if (!old)
        return;
    if (job) {
        job->canceled = true;
        job.reset();
    }
    if (tooltip)
        DestroyWindow(std::exchange(tooltip, nullptr));
    DestroyWindow(old);
    if (theme)
        CloseThemeData(std::exchange(theme, nullptr));
    if (dc)
        DeleteDC(std::exchange(dc, nullptr));
    if (bitmap)
        DeleteObject(std::exchange(bitmap, nullptr));
    if (font)
        DeleteObject(std::exchange(font, nullptr));
    entries.clear();
    hot = pressed = -1;
    retiring = tracking = false;
    notifyDock();
}

FolderStack::~FolderStack() { close(); }

integration::Icon FolderStack::collapseIcon(int side) {
    static integration::Icon cache[4];
    auto& cached = cache[side];
    if (cached)
        return cached;
    constexpr int size = 96;
    auto dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB}};
    void* pixels = nullptr;
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap) {
        DeleteDC(dc);
        return {};
    }
    auto previous = SelectObject(dc, bitmap);
    auto bits = static_cast<RGBQUAD*>(pixels);
    auto colors = surface::palette(1, false);
    surface::Paint paint{dc, nullptr, colors, {0, 0, size, size}, bits, size};
    paint.fill({4, 4, 92, 92}, RGB(103, 149, 198), 23);
    paint.fill({7, 7, 89, 89}, RGB(37, 52, 73), 20);
    POINT arrow[] = {{-18, -8}, {0, 10}, {18, -8}};
    for (auto& p : arrow) {
        if (side == 1)
            p.y = -p.y;
        else if (side >= 2) {
            std::swap(p.x, p.y);
            if (side == 2)
                p.x = -p.x;
        }
        p.x += 48;
        p.y += 48;
    }
    stroke(dc, RGB(209, 231, 255), 6, arrow);
    opaque(bits, size, {24, 24, 72, 72});
    // HICON expects straight alpha. The temporary paint surface is premultiplied.
    for (int i = 0; i < size * size; ++i) {
        auto& pixel = bits[i];
        int a = pixel.rgbReserved;
        if (a && a != 255) {
            pixel.rgbBlue = BYTE(int(pixel.rgbBlue) * 255 / a);
            pixel.rgbGreen = BYTE(int(pixel.rgbGreen) * 255 / a);
            pixel.rgbRed = BYTE(int(pixel.rgbRed) * 255 / a);
        }
    }
    SelectObject(dc, previous);
    auto mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO icon{TRUE, 0, 0, mask, bitmap};
    auto asset = std::make_shared<integration::Asset>();
    if (mask)
        asset->image = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(bitmap);
    DeleteDC(dc);
    if (asset->image)
        cached = std::move(asset);
    return cached;
}
