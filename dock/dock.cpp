#include "dock.h"
#include <commctrl.h>
static const wchar_t* dockClass = L"PrismDock.Surface";
Dock::Dock(Model& shared, HMONITOR monitor) : model(shared), c(shared.config) {
    l.init(monitor, c);
    auto r = l.area;
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = proc;
    wc.lpszClassName = dockClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    h = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                        dockClass, L"Prism", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                        nullptr, nullptr, wc.hInstance, this);
    if (!h)
        throw HRESULT_FROM_WIN32(GetLastError());
    auto drop = new integration::DropTarget;
    drop->hover = [this](POINT p, bool enter) {
        if (!enter) {
            inside = false;
            over = -1;
            schedule();
            return false;
        }
        ScreenToClient(h, &p);
        hover(p);
        return over >= 0 && c.pins[over].path == bin;
    };
    drop->add = [this](vector<wstring> paths, bool trash) { model.drop(std::move(paths), trash); };
    auto hr = RegisterDragDrop(h, drop);
    drop->Release();
    if (FAILED(hr))
        logEvent(L"drop registration failed");
    reorder();
}
Dock::~Dock() {
    logEvent(L"destroy dock");
    glass.reset();
    RevokeDragDrop(h);
    DestroyWindow(h);
}
void Dock::unpin(int i) {
    removing = i;
    schedule();
}
void Dock::reorder() {
    removing = -1;
    vector<Tile> ordered;
    for (auto& pin : c.pins) {
        auto it = std::find_if(tiles.begin(), tiles.end(), [&](auto& t) { return t.path == pin.path; });
        if (it != tiles.end())
            ordered.push_back(*it);
        else {
            Tile t{};
            t.path = pin.path;
            t.center.value = l.span / 2 + (ordered.size() + .5f - c.pins.size() * .5f) * l.step;
            ordered.push_back(t);
        }
    }
    tiles = std::move(ordered);
    schedule();
}
void Dock::initRenderer() {
    glass = std::make_unique<Glass>();
    try {
        glass->init(h, l.monitor, l.area);
        material = Material::Flat;
    } catch (HRESULT e) {
        logEvent(L"GPU fallback " + std::to_wstring(e));
        glass.reset();
        material = Material::Software;
        SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) & ~WS_EX_NOREDIRECTIONBITMAP);
    }
}
void Dock::background() {
    if (!glass && material != Material::Software)
        initRenderer();
    if (glass) {
        if (glass->start()) {
            material = Material::Real;
            KillTimer(h, 2);
        } else {
            material = Material::Flat;
            SetTimer(h, 2, 5000, nullptr);
        }
    }
    schedule();
}
wstring Dock::status() const {
    if (!wanted)
        return L"已隐藏 · 桌面捕获已停止";
    if (material == Material::Software)
        return L"兼容模式 · GDI 纯色背景";
    if (material == Material::Flat)
        return L"捕获不可用 · 无折射";
    return glass && glass->ready() ? L"实时桌面折射" : L"等待桌面纹理";
}
void Dock::evaluate() {
    auto state = watch::inspect(l.rest, l.mi.rcMonitor, c.mode, desktop);
    desktop = state.desktop;
    state.interaction = ((held >= 0 && desktop) ||
                         ((model.modal || model.preview.shown()) && wanted && own(GetForegroundWindow())));
    state.edge = edge;
    bool show = visible(c.mode, state);
    if (show == wanted) {
        if (show && (IsIconic(h) || !IsWindowVisible(h)))
            ShowWindow(h, SW_SHOWNOACTIVATE);
        return;
    }
    wanted = show;
    logEvent((show ? L"show " : L"hide ") + cls(GetForegroundWindow()));
    if (show) {
        KillTimer(h, 4);
        background();
        previous = seconds() - .016;
        tick(seconds());
        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    } else {
        if (glass)
            glass->stop();
        KillTimer(h, 2);
        inside = false;
        over = -1;
        if (state.fullscreen || state.switching) {
            reveal = {};
            ShowWindow(h, SW_HIDE);
            SetTimer(h, 4, 15000, nullptr);
            refresh = false;
        } else
            schedule();
    }
}
void Dock::checkEdge(POINT p) {
    if (c.mode != Mode::Intelligent || !c.edge)
        return;
    bool at = l.onEdge(p, c.side);
    if (at || edge) {
        if (at)
            edgeUntil = seconds() + .65;
        RECT corridor = l.rest;
        InflateRect(&corridor, 8, 8);
        if (c.side == 0)
            corridor.bottom = l.mi.rcMonitor.bottom;
        if (c.side == 1)
            corridor.top = l.mi.rcMonitor.top;
        if (c.side == 2)
            corridor.left = l.mi.rcMonitor.left;
        if (c.side == 3)
            corridor.right = l.mi.rcMonitor.right;
        bool now = at || PtInRect(&corridor, p) || seconds() < edgeUntil;
        if (now != edge) {
            edge = now;
            evaluate();
        }
        if (edge)
            SetTimer(h, 3, 700, nullptr);
    }
}
void Dock::tick(double now) {
    if (!refresh || next > now)
        return;
    refresh = false;
    double dt = std::clamp(now - previous, .001, .12);
    previous = now;
    bool anim = c.motion;
    bool moving = reveal.step(wanted ? 1.f : 0.f, dt, anim);
    if (!wanted && reveal.value <= .001f) {
        ShowWindow(h, SW_HIDE);
        SetTimer(h, 4, 15000, nullptr);
        return;
    }
    float shown = reveal.value;
    int n = int(tiles.size());
    float a = l.vertical ? pointer.y : pointer.x;
    float full = l.length;
    for (int i = 0; i < n; i++) {
        auto& t = tiles[i];
        float d = (a - l.span * .5f) / l.step - (i + .5f - n * .5f);
        float z = inside && !drag ? .48f * expf(-.65f * d * d) : 0;
        moving |= t.zoom.step(z, dt, anim);
        moving |= t.entry.step(i == removing ? 0.f : 1.f, dt, anim);
        if (i == removing)
            full -= (1 - t.entry.value) * l.step;
        full += l.icon * t.zoom.value;
    }
    float offset = (l.span - full) / 2 + l.pad;
    float cross = l.cross - (1 - shown) * l.inward * 6 * l.dpi;
    sprites.clear();
    for (int i = 0; i < n; i++) {
        auto& t = tiles[i];
        float size = l.icon * (1 + t.zoom.value);
        float goal = offset + size * .5f;
        offset += size + l.step - l.icon;
        if (i == removing)
            offset -= (1 - t.entry.value) * l.step;
        if (drag && held >= 0) {
            int to = l.index(pointer, n);
            if (i > held && i <= to)
                goal -= l.step;
            if (i < held && i >= to)
                goal += l.step;
        }
        moving |= t.center.step(goal, dt, anim);
        float pos = t.center.value;
        double age = now - t.bounce;
        float bounce = 0;
        if (anim && age >= 0 && age < .6) {
            bounce = float(fabs(sin(age * 10.472)) * (1 - age / .6) * l.icon * .46);
            moving = true;
        }
        float b = cross + l.inward * ((size - l.icon) * .5f + bounce);
        if (held == i && drag) {
            pos = a;
            b = l.vertical ? pointer.x : pointer.y;
        }
        if (i < int(model.icons.size()) && model.icons[i])
            t.icon = model.icons[i];
        float factor = t.entry.value * shown;
        sprites.push_back({t.icon ? t.icon->image : nullptr, l.vertical ? b : pos, l.vertical ? pos : b,
                           size * (.64f + .36f * factor),
                           i < int(model.running.size()) && !model.running[i].empty(), factor});
    }
    float rx = full * .5f, ry = l.icon * .5f + l.pad;
    RECT r = l.box(l.span * .5f, cross, rx, ry);
    hit = r;
    for (auto& i : sprites) {
        float s = i.size * .5f;
        RECT bounds{LONG(i.x - s), LONG(i.y - s), LONG(i.x + s + 1), LONG(i.y + s + 1)};
        UnionRect(&hit, &hit, &bounds);
    }
    float radius = std::min({c.radius * l.dpi, rx, ry});
    int margin = int(6 * l.dpi);
    if (glass)
        InflateRect(&hit, margin, margin);

    if (!EqualRect(&lastRegion, &hit)) {
        auto region =
            CreateRoundRectRgn(hit.left, hit.top, hit.right + 1, hit.bottom + 1, int(radius), int(radius));
        if (!SetWindowRgn(h, region, TRUE))
            DeleteObject(region);
        lastRegion = hit;
    }
    Params p{float(l.area.right - l.area.left),
             float(l.area.bottom - l.area.top),
             (r.left + r.right) * .5f,
             (r.top + r.bottom) * .5f,
             l.vertical ? ry : rx,
             l.vertical ? rx : ry,
             radius,
             shown * c.opacity * .01f,
             inside ? float(pointer.x) : 0.f,
             inside ? float(pointer.y) : 0.f,
             float(c.bend),
             float(c.blur),
             float(model.dark),
             c.tint * .01f,
             0,
             l.dpi};
    if (glass) {
        try {
            bool save = snapshot && wanted && shown > .999f && !moving &&
                        model.icons.size() == tiles.size() && (glass->ready() || material == Material::Flat);
            glass->draw(p, sprites, save, save);
            if (save)
                snapshot = false;
        } catch (HRESULT hr) {
            PostMessageW(h, LOST, hr, 0);
        }
    } else
        InvalidateRect(h, nullptr, FALSE);
    if (removing >= 0 && tiles[removing].entry.value == 0 && !moving)
        removing = -1;
    if (moving) {
        refresh = true;
        next = now + 1. / (c.eco ? 30 : l.hz);
    }
}
void Dock::paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    if (!glass) {
        auto brush = CreateSolidBrush(model.dark ? RGB(29, 35, 44) : RGB(235, 241, 249));
        FillRect(dc, &hit, brush);
        DeleteObject(brush);
        for (auto s : sprites)
            if (s.icon)
                DrawIconEx(dc, int(s.x - s.size / 2), int(s.y - s.size / 2), s.icon, int(s.size), int(s.size),
                           0, nullptr, DI_NORMAL);
    }
    EndPaint(h, &ps);
}
void Dock::hover(POINT p) {
    pointer = p;
    inside = true;
    if (!tracking) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
        tracking = TrackMouseEvent(&t) != FALSE;
    }
    over = l.index(p, int(tiles.size()));
    float best = 1e9f;
    for (int i = 0; i < int(sprites.size()); i++) {
        auto s = sprites[i];
        float d = fabsf(l.vertical ? s.y - p.y : s.x - p.x);
        if (d < best) {
            over = i;
            best = d;
        }
    }
    if (held >= 0 &&
        (abs(p.x - down.x) > GetSystemMetrics(SM_CXDRAG) || abs(p.y - down.y) > GetSystemMetrics(SM_CYDRAG)))
        drag = true;
    schedule();
}
void Dock::invoke(int i) {
    model.scan();
    auto& handles = model.running[i];
    if (handles.size() > 1)
        model.preview.open(handles, l.mi.rcWork, l.rest, c.side, l.dpi);
    else if (!handles.empty())
        integration::activate(handles.front());
    else {
        tiles[i].bounce = seconds();
        schedule();
        integration::launch(h, c.pins[i].path);
    }
}
void Dock::input(UINT m, WPARAM, LPARAM lp) {
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (m == WM_MOUSELEAVE) {
        tracking = false;
        inside = false;
        over = -1;
        schedule();
        return;
    }
    hover(p);
    if (m == WM_LBUTTONDOWN && removing < 0) {
        held = over;
        down = p;
        drag = false;
        SetCapture(h);
    }
    if (m == WM_LBUTTONUP && held >= 0) {
        int from = std::exchange(held, -1);
        bool moved = std::exchange(drag, false);
        ReleaseCapture();
        RECT keep = l.rest;
        OffsetRect(&keep, -l.area.left, -l.area.top);
        InflateRect(&keep, int(28 * l.dpi), int(28 * l.dpi));
        if (moved)
            model.move(from, PtInRect(&keep, p) ? l.index(p, int(tiles.size())) : -1);
        else
            invoke(from);
        PostMessageW(model.hub, RECHECK, 0, 0);
    }
    if (m == WM_RBUTTONUP && removing < 0) {
        ClientToScreen(h, &p);
        model.menu(over, p);
    }
}
LRESULT CALLBACK Dock::proc(HWND h, UINT m, WPARAM w, LPARAM lp) {
    if (m == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCTW*)lp)->lpCreateParams));
    auto d = (Dock*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!d)
        return DefWindowProcW(h, m, w, lp);
    switch (m) {
    case WM_PAINT:
        d->paint();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        d->input(m, w, lp);
        return 0;
    case WM_CAPTURECHANGED:
        d->held = -1;
        d->drag = false;
        d->schedule();
        return 0;
    case WM_TIMER:
        if (w == 4) {
            KillTimer(h, 4);
            if (!d->wanted && d->glass) {
                d->glass.reset();
                d->material = Material::Cold;
            }
        }
        if (w == 2 && d->wanted)
            d->background();
        if (w == 3) {
            KillTimer(h, 3);
            POINT p;
            GetCursorPos(&p);
            d->checkEdge(p);
            KillTimer(h, 3);
        }
        return 0;
    case FRAME:
        if (d->wanted) {
            d->schedule();
            logEvent(L"texture");
        }
        return 0;
    case LOST:
        logEvent(L"device lost " + std::to_wstring((long)w));
        d->glass.reset();
        d->material = Material::Cold;
        if (d->wanted) {
            SetTimer(h, 2, 1500, nullptr);
            d->schedule();
        }
        return 0;
    case WM_DPICHANGED:
        PostMessageW(d->model.hub, RESETDOCK, 0, 0);
        return 0;
    case WM_CLOSE:
        return 0;
    }
    return DefWindowProcW(h, m, w, lp);
}
