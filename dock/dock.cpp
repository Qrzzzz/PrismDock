#include "dock.h"
#include "label.h"
#include <commctrl.h>
integration::Icon status::badge(int number, Mark mark, float dpi) {
    // Cache small antialiased keycap glyphs for both the Direct3D and GDI surfaces.
    static vector<std::pair<int, integration::Icon>> keycaps;
    float scale = std::max(1.f, dpi);
    int box = keycapBox(scale);
    int shadow = keycapShadow(scale);
    int cacheKey = (box << 8) | (int(mark) << 4) | number;
    for (auto& [k, cached] : keycaps)
        if (k == cacheKey)
            return cached;
    const int d = box + 2 * shadow;
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), d, -d, 1, 32, BI_RGB}};
    RGBQUAD* bits = nullptr;
    auto dc = CreateCompatibleDC(nullptr);
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    if (!bitmap) {
        DeleteDC(dc);
        return {};
    }
    auto old = SelectObject(dc, bitmap);
    RECT bounds{shadow, shadow - 1, d - shadow, d - shadow - 1};
    int fontPx = std::max(10, int(std::round(12 * scale)));
    auto font = CreateFontW(-fontPx, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                            ANTIALIASED_QUALITY, 0, L"Segoe UI");
    auto previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    auto text = std::to_wstring(number);
    DrawTextW(dc, text.c_str(), -1, &bounds, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    GdiFlush();
    // Match LabelSurface's matte SDF panel, 1.45 px rim, and soft directional shadow.
    float radius = 6.5f * scale, half = box * .5f;
    bool dark = mark == Mark::Dark || mark == Mark::SelectedDark;
    bool selected = mark == Mark::SelectedLight || mark == Mark::SelectedDark;
    for (int y = 0; y < d; ++y)
        for (int x = 0; x < d; ++x) {
            float dx = std::fabs(x + .5f - d * .5f) - half + radius;
            float dy = std::fabs(y + .5f - d * .5f) - half + radius;
            float dist = std::sqrt(std::max(0.f, dx) * std::max(0.f, dx) +
                                   std::max(0.f, dy) * std::max(0.f, dy)) -
                         radius + std::min(0.f, std::max(dx, dy));
            float cover = std::clamp(.5f - dist, 0.f, 1.f);
            float rim = std::clamp(dist + 1.45f, 0.f, 1.f);
            float ink = bits[y * d + x].rgbRed / 255.f;
            float falloff = std::max(0.f, dist) / (3.f * scale);
            float shade = (.11f + .13f * y / d) * std::exp(-.5f * falloff * falloff);
            float panel = dark ? (selected ? 46.f : 35.f) + rim * (selected ? 62.f : 47.f)
                               : (selected ? 253.f : 250.f) - rim * (selected ? 48.f : 36.f);
            float fill = cover * (.93f + .07f * ink);
            BYTE a = BYTE(.5f + 255.f * std::clamp(fill + shade * (1.f - cover), 0.f, 1.f));
            BYTE v = BYTE(.5f + fill * std::lerp(panel, dark ? 251.f : 27.f, ink));
            bits[y * d + x] = {v, v, v, a};
        }
    SelectObject(dc, previous);
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
    auto mask = CreateBitmap(d, d, 1, 1, nullptr);
    ICONINFO ii{TRUE, 0, 0, mask, bitmap};
    auto icon = std::make_shared<integration::Asset>();
    icon->image = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(bitmap);
    keycaps.push_back({cacheKey, icon});
    return icon;
}
static const wchar_t* dockClass = L"PrismDock.Surface";
Dock::Dock(Model& shared, HMONITOR monitor) : model(shared), c(shared.config) {
    l.init(monitor, model.layoutConfig());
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
    // Warm the graphics device without attaching the window or starting capture.
    if (keepWarm())
        prepared = std::async(std::launch::async, [monitor, r] {
            auto renderer = std::make_unique<Glass>();
            renderer->prepare(monitor, r);
            return renderer;
        });
    auto drop = new integration::DropTarget;
    drop->allow = [this]() { return !model.modal && removing < 0; };
    drop->canPin = [this]() { return !c.pinLock && dragTarget < 0 && !switched; };
    drop->preview = [this](wstring path) {
        dragPath = std::move(path);
        if (!dragIcon || dragIcon->path != dragPath) {
            dragIcon.reset();
            model.requestDrag(dragPath);
        }
    };
    drop->hover = [this](POINT p, bool enter) {
        if (!enter) {
            if (label)
                ShowWindow(label, SW_HIDE);
            inside = false;
            external = false;
            KillTimer(h, 9);
            dragTarget = -1;
            switched = false;
            if (choosingDrop)
                targetSince = seconds();
            trashHover = false;
            over = -1;
            schedule();
            return false;
        }
        if (!choosingDrop)
            model.preview.close();
        model.folderStack.dismiss();
        model.appLibrary.dismiss();
        ScreenToClient(h, &p);
        if (model.keyboard == h)
            navigate(VK_ESCAPE);
        external = true;
        pointer = p;
        inside = true;
        bool wasTrash = trashHover;
        if (!wasTrash && label && IsWindowVisible(label))
            ShowWindow(label, SW_HIDE);
        int n = int(tiles.size());
        float axis = l.vertical ? p.y : p.x;
        int nearest =
            std::clamp(int(floorf((axis - l.span * .5f + l.divider * .5f) / l.step + n * .5f)), 0, n - 1);
        float binPos = l.span * .5f + (nearest + .5f - n * .5f) * l.step - l.divider * .5f;
        trashHover = !integration::isWeb(dragPath) && nearest != l.more && nearest != library &&
                     nearest < int(c.pins.size()) && c.pins[nearest].path == bin &&
                     fabsf(axis - binPos) < l.icon * .46f;
        float centerAxis = binPos + (nearest >= int(c.pins.size()) ? l.divider : 0.f);
        bool running = nearest < int(model.running.size()) && model.running[nearest].count;
        int target = c.dragSwitch && running && !trashHover && nearest != l.more && nearest != library &&
                             fabsf(axis - centerAxis) < l.icon * .34f
                         ? nearest
                         : -1;
        if (target != dragTarget) {
            KillTimer(h, 9);
            if (choosingDrop) {
                KillTimer(h, 10);
                model.preview.close();
                choosingDrop = false;
            }
            switched = false;
            dragTarget = target;
            if (target >= 0)
                SetTimer(h, 9, 500, nullptr);
        }
        insertion = slot(p);
        lastInsert = insertion;
        over = trashHover ? nearest : -1;
        if (wasTrash != trashHover) {
            if (label)
                ShowWindow(label, SW_HIDE);
            if (trashHover && c.trashHint) {
                float side = l.icon * 1.32f;
                float center = l.cross + l.inward * (side - l.icon) * .5f;
                Sprite target{nullptr, l.vertical ? center : binPos, l.vertical ? binPos : center, side,
                              false};
                labelAxis = l.vertical ? p.y : p.x;
                labelDigit = 0;
                labelPop = {1.f, 0.f};
                floating.drawLabel(label, h, l, target, i18n::tr(L"松开以移入回收站"), model.dark, labelAxis, true);
            }
        }
        schedule();
        return trashHover;
    };
    drop->add = [this](vector<wstring> paths, bool trash) {
        model.drop(std::move(paths), trash, lastInsert);
    };
    auto hr = RegisterDragDrop(h, drop);
    drop->Release();
    if (FAILED(hr))
        logEvent(L"drop registration failed");
    reorder();
}
Dock::~Dock() {
    if (label)
        DestroyWindow(label);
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
    size_t itemCount = model.items.size();
    if (l.more >= 0)
        itemCount = std::min(itemCount, size_t(l.more + 1));
    else if (model.settingsVisual)
        itemCount = std::min(itemCount, c.pins.size() + l.recentCapacity);
    bool showLibrary = c.appLibrary;
    library = showLibrary ? int(itemCount) : -1;
    size_t count = itemCount + (showLibrary ? 1 : 0);
    bool hasRecent = l.more < 0 && itemCount > c.pins.size();
    l.resize(int(count), hasRecent);
    if (tiles.empty())
        extent.value = l.length;
    vector<Tile> ordered;
    ordered.reserve(count);
    for (size_t index = 0; index < count; ++index) {
        bool isLibrary = int(index) == library;
        wstring path = isLibrary ? wstring(L"prism:app-library") : model.items[index].path;
        wstring arguments = isLibrary ? wstring{} : model.items[index].arguments;
        auto it = std::find_if(tiles.begin(), tiles.end(),
                               [&](auto& t) { return t.path == path && t.arguments == arguments; });
        if (it != tiles.end())
            ordered.push_back(std::move(*it));
        else {
            Tile t{};
            t.path = std::move(path);
            t.arguments = std::move(arguments);
            if (tiles.empty() || int(index) == l.more || isLibrary)
                t.entry.value = 1.f;
            if (!isLibrary && !external && dragPath == t.path) {
                t.entry.value = dragIcon ? opening.value * .7f : 0.f;
                extent.value += opening.value * l.step;
                opening = {};
                insertion = -1;
            }
            if (!isLibrary && dragIcon && dragIcon->path == t.path) {
                t.icon = std::move(dragIcon);
            }
            t.center.value = l.span / 2 + (ordered.size() + .5f - count * .5f) * l.step +
                             (ordered.size() < c.pins.size() ? -.5f : .5f) * l.divider;
            ordered.push_back(std::move(t));
        }
    }
    tiles = std::move(ordered);
    schedule();
}
void Dock::updateVisual(bool geometry, bool captureRange) {
    if (geometry) {
        auto oldArea = l.area;
        l.init(l.monitor, model.layoutConfig());
        bool reposition = !EqualRect(&oldArea, &l.area);
        if (reposition) {
            glass.reset();
            prepared = {};
            // The previous renderer can still have posted messages for this HWND.
            MSG message{};
            while (PeekMessageW(&message, h, FRAME, LOST, PM_REMOVE)) {}
            if (material != Material::Software)
                material = Material::Cold;
            slide = 0;
            SetWindowPos(h, nullptr, l.area.left, l.area.top, l.area.right - l.area.left,
                         l.area.bottom - l.area.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (label)
            ShowWindow(label, SW_HIDE);
        KillTimer(h, 6);
        inside = false;
        over = -1;
        reorder();
        extent = {l.length, 0};
        for (size_t i = 0; i < tiles.size(); ++i)
            tiles[i].center = {l.span * .5f + (i + .5f - tiles.size() * .5f) * l.step +
                                   (i < c.pins.size() ? -.5f : .5f) * l.divider, 0};
        if (wanted && reposition) {
            background();
            captureRange = false;
        }
    }
    if (captureRange && glass && wanted && !model.shareView && !model.snipping) {
        glass->pause();
        background();
    }
    schedule();
}
void Dock::initRenderer() {
    try {
        glass = prepared.valid() ? prepared.get() : std::make_unique<Glass>();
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
    if (glass && !model.snipping && (!model.shareView || !glass->ready())) {
        // Refraction bends inwards. Only the outermost blur taps extend past the glass.
        int blur = model.settingsVisual ? 24 : c.blur;
        auto crop = l.box(l.span * .5f, l.cross, l.span * .5f, l.icon * .5f + l.pad + blur * l.dpi + 2);
        if (glass->start(crop, c.eco)) {
            material = Material::Real;
            KillTimer(h, 2);
        } else {
            material = Material::Flat;
            SetTimer(h, 2, 5000, nullptr);
        }
    }
    schedule();
}
void Dock::freezeForSnip() {
    if (wanted && glass) {
        // Stop accepting desktop frames before making the surface capturable.
        glass->stop();
    }
}
void Dock::sharingChanged() {
    evaluate();
    if (!model.shareView && wanted)
        background();
    if (model.shareView && glass && glass->ready()) {
        glass->stop();
        KillTimer(h, 2);
        schedule();
    }
}
int Dock::slot(POINT p) const {
    float pos = (l.vertical ? p.y : p.x) - l.span * .5f + l.divider * .5f;
    return std::clamp(int(std::round(pos / l.step + tiles.size() * .5f)), 0,
                      l.more >= 0 ? l.more : int(c.pins.size()));
}
void Dock::navigate(UINT key) {
    bool starting = model.keyboard != h;
    if (key >= '1' && key <= '9') {
        int index = int(key - '1');
        if (index >= int(c.pins.size()) || index >= int(tiles.size()) || index == l.more ||
            index == library)
            return;
        over = index;
        key = VK_RETURN;
    }
    KillTimer(h, 6);
    if (label)
        ShowWindow(label, SW_HIDE);
    int n = int(tiles.size());
    if (!n || key == VK_ESCAPE || key == VK_RETURN) {
        model.keyboard = nullptr;
        model.repeatDelay = 0;
        KillTimer(model.hub, 13);
        KillTimer(model.hub, 14);
        int selected = std::exchange(over, -1);
        inside = false;
        schedule();
        if (key == VK_RETURN && selected >= 0 && selected < n)
            invoke(selected, Invoke::Keyboard);
        PostMessageW(model.hub, RECHECK, 0, 0);
        return;
    }
    model.keyboard = h;
    GetCursorPos(&keyboardCursor);
    int step = key == VK_LEFT || key == VK_UP ? -1 : 1;
    over = starting ? 0 : (over + step + n) % n;
    float axis =
        l.span / 2 + (over + .5f - n * .5f) * l.step + (over < int(c.pins.size()) ? -.5f : .5f) * l.divider;
    pointer = {LONG(axis), LONG(l.cross)};
    if (l.vertical)
        std::swap(pointer.x, pointer.y);
    inside = true;
    schedule();
    SetTimer(h, 6, 140, nullptr);
}
void Dock::evaluate() {
    if (model.snipping || watch::snippingOverlay(GetForegroundWindow()))
        return;
    // The edge override still respects fullscreen and task switching, but needs no overlap scan.
    auto state = watch::inspect(l.rest, l.mi.rcMonitor, edge ? Mode::Always : c.mode, desktop);
    desktop = state.desktop;
    state.interaction = choosingDrop || model.keyboard == h || (inside && seconds() < model.wheelUntil) ||
                        (((held >= 0 || middleHeld >= 0) && desktop) ||
                         ((model.modal || model.preview.shown() || model.folderStack.sourceIs(h)) && wanted &&
                          own(GetForegroundWindow())));
    state.edge = edge;
    bool show = ((model.shareView || (model.settingsVisual && own(GetForegroundWindow()))) &&
                 !state.fullscreen && !state.switching) || visible(c.mode, state);
    if (c.mode == Mode::Intelligent && !show && external && !state.fullscreen && !state.switching)
        show = true;
    if (!show && model.keyboard == h)
        navigate(VK_ESCAPE);
    if (show == wanted) {
        if (show &&
            (IsIconic(h) || !IsWindowVisible(h) || !(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST))) {
            if (IsIconic(h))
                ShowWindow(h, SW_RESTORE);
            SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            schedule();
        }
        return;
    }
    // A reveal during startup must not wait for the driver on the message loop.
    if (show && prepared.valid() && prepared.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        SetTimer(h, 5, 16, nullptr);
        return;
    }
    wanted = show;
    if (!show && model.preview.sourceIs(h))
        model.preview.close();
    if (!show && model.folderStack.sourceIs(h))
        model.folderStack.close();
    logEvent((show ? L"show " : L"hide ") + cls(GetForegroundWindow()));
    if (show) {
        KillTimer(h, 4);
        background();
        next = 0;
        previous = seconds() - 1. / l.hz;
        tick(seconds());
        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    } else {
        if (label)
            ShowWindow(label, SW_HIDE);
        KillTimer(h, 6);
        if (glass)
            glass->pause();
        KillTimer(h, 2);
        inside = false;
        over = -1;
        if (state.fullscreen || state.switching) {
            if (glass)
                glass->discardCapture();
            reveal = {};
            ShowWindow(h, SW_HIDE);
            if (!keepWarm())
                SetTimer(h, 4, 15000, nullptr);
            refresh = false;
        } else
            schedule();
    }
}
void Dock::checkEdge(POINT p) {
    if (c.mode != Mode::Intelligent || !c.edge)
        return;
    auto zone = Layout::edgeZone(l.mi, l.dpi, c.side, c.edgeWidth);
    bool at = PtInRect(&zone, p);
    if (!at || edge) {
        if (edgeStart) {
            KillTimer(h, 8);
            edgeStart = 0;
        }
    } else if (c.edgeDelay) {
        if (!edgeStart) {
            edgeStart = seconds();
            SetTimer(h, 8, c.edgeDelay, nullptr);
            return;
        }
        double remaining = c.edgeDelay - (seconds() - edgeStart) * 1000;
        if (remaining > 0) {
            SetTimer(h, 8, UINT(std::ceil(remaining)), nullptr);
            return;
        }
        KillTimer(h, 8);
        edgeStart = 0;
    }
    if (at || edge) {
        if (at && !edge)
            edgeUntil = seconds() + .2;
        RECT corridor = l.rest;
        InflateRect(&corridor, 8, 8);
        if (wanted && inside) {
            RECT current = hit;
            OffsetRect(&current, l.area.left, l.area.top);
            UnionRect(&corridor, &corridor, &current);
        }
        if (c.side == 0)
            corridor.bottom = l.mi.rcMonitor.bottom;
        if (c.side == 1)
            corridor.top = l.mi.rcMonitor.top;
        if (c.side == 2)
            corridor.left = l.mi.rcMonitor.left;
        if (c.side == 3)
            corridor.right = l.mi.rcMonitor.right;
        bool within = at || PtInRect(&corridor, p) || model.preview.sourceIs(h) || model.folderStack.sourceIs(h);
        double remaining = edgeUntil - seconds();
        bool now = within || remaining > 0;
        if (now != edge) {
            edge = now;
            // Update the controller's scan and screenshot subscriptions along with visibility.
            PostMessageW(model.hub, RECHECK, 0, 0);
        }
        if (edge)
            SetTimer(h, 3, within ? 400 : UINT(std::ceil(remaining * 1000)), nullptr);
    }
}
void Dock::tick(double now) {
    if (!refresh || next > now)
        return;
    refresh = false;
    const auto& look = model.visual();
    double dt = now - previous > .1 ? 1. / l.hz : std::max(.001, now - previous);
    if (trace && inside && now - previous < .1)
        logEvent(L"frame_us " + std::to_wstring(int((now - previous) * 1000000)));
    previous = now;
    bool anim = model.animate();
    bool moving = reveal.step(wanted ? 1.f : 0.f, dt, anim, wanted ? 17.f : 16.f, wanted ? 13.f : 9.f);
    if (!wanted && reveal.value <= .001f) {
        if (!IsWindowVisible(h))
            return;
        reveal = {};
        if (glass)
            glass->discardCapture();
        ShowWindow(h, SW_HIDE);
        if (!keepWarm())
            SetTimer(h, 4, 15000, nullptr);
        return;
    }
    // Translate the complete surface, keeping its contents inside the swap chain.
    auto screen = l.mi.rcMonitor;
    int room = l.vertical ? (l.inward < 0 ? screen.right - l.area.right : l.area.left - screen.left)
                          : (l.inward < 0 ? screen.bottom - l.area.bottom : l.area.top - screen.top);
    int offsetPx =
        int(std::round(-l.inward * (1 - reveal.value) * std::min(l.icon * .65f, float(std::max(0, room)))));
    if (slide != offsetPx) {
        slide = offsetPx;
        SetWindowPos(h, nullptr, l.area.left + (l.vertical ? slide : 0),
                     l.area.top + (l.vertical ? 0 : slide), 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSENDCHANGING);
    }
    float shown = std::clamp(reveal.value * 1.22f, 0.f, 1.f);
    shown = shown * shown * (3 - 2 * shown);
    int n = int(tiles.size());
    float a = l.vertical ? pointer.y : pointer.x;
    int lifted = drag && !c.pinLock && held >= 0 && held < n ? held : -1;
    int to = lifted >= 0 ? dragDestination(lifted, pointer) : -1;
    bool pinning = lifted >= int(c.pins.size()) && to >= 0;
    moving |=
        opening.step(external && !trashHover && dragTarget < 0 && !c.pinLock ? 1.f : 0.f, dt, anim, 24, 15);
    float space = opening.value * l.step;
    float length = l.length - (removing >= 0 ? l.step : 0.f);
    moving |= extent.step(length, dt, anim, 21, 15);
    float magnification = 0;
    bool stackOpen = model.folderStack.sourceIs(h);
    if (stackOpen)
        model.folderStack.setDark(model.dark);
    if (model.appLibrary.shown())
        model.appLibrary.setDark(model.dark);
    if (!external && space < .01f && dragIcon) {
        dragIcon.reset();
    }
    for (int i = 0; i < n; i++) {
        auto& t = tiles[i];
        bool isLibrary = i == library;
        bool expanded = !isLibrary && model.folderStack.openedAt(h, i);
        float d = (a - l.span * .5f + (i < int(c.pins.size()) ? .5f : -.5f) * l.divider) / l.step -
                  (i + .5f - n * .5f);
        float z = external    ? ((trashHover && over == i) || dragTarget == i ? .32f : 0.f)
                  : held == i ? .48f
                  : stackOpen ? (expanded ? .34f : 0.f)
                              : (inside && !drag ? .48f * expf(-.65f * d * d) : 0);
        moving |= t.zoom.step(z, dt, anim, inside ? 48.f : 26.f);
        moving |= t.lift.step(i == lifted ? 1.f : 0.f, dt, anim, 24, 19);
        if (!isLibrary && i < int(model.icons.size()) && model.icons[i] && model.icons[i]->path == t.path)
            t.icon = model.icons[i];
        if (t.icon || i == removing || isLibrary)
            moving |= t.entry.step(i == removing ? 0.f : 1.f, dt, anim, 19, 14);
        magnification += l.icon * t.zoom.value * (1 - t.lift.value);
    }
    // Magnification is already animated. Apply its displacement in this frame,
    // independent of the spring that handles changes to the slot order.
    float full = extent.value + space + magnification;
    float offset = (l.span - length - space) * .5f + l.pad, shift = -magnification * .5f;
    bool numbered = model.keyboard == h && c.digits;
    if (numbered && numbersSince < 0) {
        numbersSince = now;
        numbersOrigin = over >= 0 ? over : 0;
    } else if (!numbered)
        numbersSince = -1;
    bool labelVisible = label && IsWindowVisible(label);
    bool previewing = model.preview.shown() || model.folderStack.shown() || model.appLibrary.shown();
    float cross = l.cross;
    float ghost = 0;
    dividerPos = 0;
    if (!l.divider)
        separator = {};
    sprites.clear();
    for (int i = 0; i < n; i++) {
        auto& t = tiles[i];
        bool isLibrary = i == library;
        if (i == insertion) {
            ghost = offset + shift + space * .5f - (l.step - l.icon) * .5f;
            offset += space;
        }
        if (l.divider > 0 && i == int(c.pins.size())) {
            float goal = offset + (l.divider - (l.step - l.icon)) * .5f + (pinning ? l.step : 0.f);
            moving |= separator.step(goal, dt, anim && separator.value > 0, 21, 15);
            dividerPos = separator.value + shift;
            offset += l.divider;
        }
        float size = l.icon * (1 + t.zoom.value);
        float goal = offset + l.icon * .5f;
        if (i == removing)
            goal -= l.step * .5f;
        else
            offset += l.step;
        if (to >= 0) {
            if (i > lifted && i <= to)
                goal -= l.step;
            if (i < lifted && i >= to)
                goal += l.step;
        }
        if (i == lifted) {
            t.center = {a, 0};
            t.dragCross = (l.vertical ? pointer.x : pointer.y) - cross + l.inward * .09f * l.icon;
        } else
            moving |= t.center.step(goal, dt, anim, 21, 15);
        // A lifted icon follows the pointer without widening its old slot.
        float extra = (size - l.icon) * (1 - t.lift.value);
        float pos = i == lifted ? a : t.center.value + shift + extra * .5f;
        shift += extra;
        double age = now - t.bounce;
        float bounce = 0;
        if (anim && age >= 0 && age < .52) {
            float t = age < .32 ? float(age / .32) : float((age - .32) / .20);
            bounce = 4 * t * (1 - t) * l.icon * (age < .32 ? .32f : .075f);
            moving = true;
        }
        float b = cross + l.inward * ((size - l.icon) * .5f + bounce - (1 - t.entry.value) * l.icon * .18f);
        b += t.dragCross * t.lift.value;
        float factor = std::clamp(t.entry.value, 0.f, 1.f) * shown;
        auto state = (!isLibrary && i < int(model.running.size())) ? model.running[i] : Model::Running{};
        bool expanded = !isLibrary && model.folderStack.openedAt(h, i);
        auto artwork = isLibrary ? model.appLibrary.entryIcon(model.dark, look.squircleIcons, model.icons)
                                 : (expanded && t.icon ? FolderStack::activeFolderIcon(t.icon, model.dark) : t.icon);
        sprites.push_back({artwork && i != l.more ? artwork->image : nullptr, l.vertical ? b : pos,
                           l.vertical ? pos : b, size * (.68f + .32f * t.entry.value), state.count, factor,
                           artwork, state.front, i == l.more, state.progress});
        sprites.back().squircle = look.squircleIcons && i != l.more && !isLibrary;
        if (look.reflections && (expanded || t.zoom.value > .01f)) {
            float zoom = expanded ? .92f : std::min(t.zoom.value / .48f, 1.f);
            float distance = std::abs(t.dragCross * t.lift.value) / l.icon;
            sprites.back().reflection = zoom * zoom * std::clamp(1.25f - distance, 0.f, 1.f);
        }
    }
    for (int i = 0; i < n; ++i) {
        if (i == l.more || i == library || i == lifted || model.folderStack.openedAt(h, i))
            continue;
        Sprite tileSprite = sprites[i];
        bool eligible = numbered && i < 9 && i < int(c.pins.size());
        bool handedOver = labelVisible && over == i && labelDigit == i + 1;
        bool dodged = previewing;
        double delay = numbersSince >= 0 ? std::abs(i - numbersOrigin) * .018 : 0.;
        bool ready = !anim || now - numbersSince >= delay;
        if (eligible && !handedOver && !dodged && !ready)
            moving = true;
        bool active = eligible && !handedOver && !dodged && ready;
        moving |= tiles[i].keycap.step(active ? 1.f : 0.f, dt, anim,
                                       active ? 22.f : handedOver ? 42.f : 36.f, active ? 16.f : 0.f);
        float v = tiles[i].keycap.value;
        if (v > .01f && i < 9 && i < int(c.pins.size())) {
            bool selected = over == i && numbered;
            auto mark = selected ? (model.dark ? status::Mark::SelectedDark : status::Mark::SelectedLight)
                                 : (model.dark ? status::Mark::Dark : status::Mark::Light);
            if (auto icon = status::badge(i + 1, mark, l.dpi)) {
                float texSize = float(status::keycapSpan(l.dpi));
                float scaleAnim = (.78f + .22f * v) * (selected ? 1.08f : 1.f);
                float gap = tileSprite.size * .5f + (10.f + 6.f * v) * l.dpi;
                float kx = l.vertical ? tileSprite.x + l.inward * gap : tileSprite.x;
                float ky = l.vertical ? tileSprite.y : tileSprite.y + l.inward * gap;
                float focus = std::min(tiles[i].zoom.value / .48f, 1.f);
                float alpha = std::clamp(v * 1.4f, 0.f, 1.f) * (.86f + .14f * focus);
                sprites.push_back(
                    {icon->image, kx, ky, texSize * scaleAnim, 0, tileSprite.opacity * alpha, icon});
            }
        }
    }
    if (insertion == n)
        ghost = offset + shift + space * .5f - (l.step - l.icon) * .5f;
    if (dragIcon && ghost > 0 && space > .1f) {
        float side = l.icon * .86f * opening.value;
        sprites.push_back({dragIcon->image, l.vertical ? cross : ghost, l.vertical ? ghost : cross, side,
                           false, .88f * opening.value, dragIcon});
        sprites.back().squircle = look.squircleIcons;
    }
    if (labelVisible && inside && over >= 0 && over < n) {
        bool popMoving = labelPop.step(1.f, dt, anim, 28.f, 12.f);
        moving |= popMoving;
        if (labelAxis != int(a)) {
            labelAxis = int(a);
            floating.drawLabel(label, h, l, sprites[over], trashHover ? i18n::tr(L"松开以移入回收站") : labelText,
                               model.dark, labelAxis, trashHover, labelDigit, labelPop.value);
        } else if (popMoving || (anim && std::abs(tiles[over].zoom.velocity) > .01f))
            floating.present(label, l, sprites[over], labelPop.value);
    }
    float rx = full * .5f, ry = l.icon * .5f + l.pad;
    RECT r = l.box(l.span * .5f, cross, rx, ry);
    hit = r;
    for (auto& i : sprites) {
        float s = i.size * .5f;
        RECT bounds{LONG(i.x - s), LONG(i.y - s), LONG(i.x + s + 1), LONG(i.y + s + 1)};
        UnionRect(&hit, &hit, &bounds);
    }
    // Concentric Apple-style corner radius: R_dock = R_icon + pad, clamped to half-extents.
    float radius = std::min({l.icon * 0.2237f + l.pad, rx, ry});
    int margin = int(6 * l.dpi);
    if (glass)
        InflateRect(&hit, margin, margin);

    if (!EqualRect(&lastRegion, &hit) || regionRadius != int(radius)) {
        int diameter = int(std::round(radius * 2.f));
        auto region =
            CreateRoundRectRgn(hit.left, hit.top, hit.right + 1, hit.bottom + 1, diameter, diameter);
        if (!SetWindowRgn(h, region, !glass))
            DeleteObject(region);
        lastRegion = hit;
        regionRadius = int(radius);
    }
    Params p{float(l.area.right - l.area.left),
             float(l.area.bottom - l.area.top),
             (r.left + r.right) * .5f,
             (r.top + r.bottom) * .5f,
             l.vertical ? ry : rx,
             l.vertical ? rx : ry,
             radius,
             shown * look.opacity * .01f,
             inside ? float(pointer.x) : 0.f,
             inside ? float(pointer.y) : 0.f,
             float(look.bend),
             float(look.blur),
             float(model.dark),
             look.tint * .01f,
             0,
             l.dpi};
    p.separator = dividerPos;
    p.inward = l.inward;
    p.vertical = l.vertical ? 1.f : 0.f;
    if (glass) {
        bool save = snapshot && wanted && shown > .999f && !moving &&
                    model.icons.size() == model.items.size() &&
                    (glass->ready() || material == Material::Flat);
        // Paint above the other icons, but keep the original indices for hit testing.
        if (lifted >= 0)
            std::swap(sprites[lifted], sprites.back());
        glass->submit(p, sprites, save);
        if (lifted >= 0)
            std::swap(sprites[lifted], sprites.back());
        if (save)
            snapshot = false;
    } else
        InvalidateRect(h, nullptr, FALSE);
    // Eco throttles desktop capture, independently of pointer and animation frames.
    double frame = 1. / l.hz;
    next = (next > 0 && now - next < frame * .25 ? next : now) + frame;
    if (moving)
        refresh = true;
}
void Dock::paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    if (!glass) {
        auto brush = CreateSolidBrush(model.dark ? RGB(29, 35, 44) : RGB(235, 241, 249));
        FillRect(dc, &hit, brush);
        DeleteObject(brush);
        if (dividerPos > 0) {
            auto line = l.box(dividerPos, l.cross, .5f, (l.icon * .5f + l.pad) * .64f);
            auto ink = CreateSolidBrush(model.dark ? RGB(122, 127, 136) : RGB(158, 165, 174));
            FillRect(dc, &line, ink);
            DeleteObject(ink);
        }
        auto drawSprite = [&](const Sprite& s) {
            if (s.icon)
                DrawIconEx(dc, int(s.x - s.size / 2), int(s.y - s.size / 2), s.icon, int(s.size), int(s.size),
                           0, nullptr, DI_NORMAL);
            s.marks(l.dpi, l.vertical, l.inward, model.dark,
                    [&](float x, float y, float w, float h, COLORREF c) {
                        auto brush = CreateSolidBrush(c);
                        auto old = SelectObject(dc, brush);
                        auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
                        int r = int(std::round(std::min(w, h)));
                        RoundRect(dc, int(x - w / 2), int(y - h / 2), int(x + w / 2), int(y + h / 2), r, r);
                        SelectObject(dc, pen);
                        SelectObject(dc, old);
                        DeleteObject(brush);
                    });
        };
        int lifted = drag ? held : -1;
        for (int i = 0; i < int(sprites.size()); ++i)
            if (i != lifted)
                drawSprite(sprites[i]);
        if (lifted >= 0 && lifted < int(sprites.size()))
            drawSprite(sprites[lifted]);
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
    int last = over;
    over = l.index(p, int(tiles.size()));
    float best = 1e9f;
    for (int i = 0; i < int(std::min(tiles.size(), sprites.size())); i++) {
        const auto& s = sprites[i];
        float d = fabsf(l.vertical ? s.y - p.y : s.x - p.x);
        if (d < best) {
            over = i;
            best = d;
        }
    }
    if (last != over && held < 0 && middleHeld < 0) {
        if (label)
            ShowWindow(label, SW_HIDE);
        KillTimer(h, 6);
        if (!model.preview.returnTo(h, over)) {
            model.preview.leave();
            int delay = c.hoverPreviews ? c.previewDelay : Config::defaultPreviewDelay;
            SetTimer(h, 6, last < 0 && !model.preview.shown() ? delay : std::min(150, delay), nullptr);
        }
    }
    if (held >= 0 && held != l.more && held != library && !model.modal &&
        (abs(p.x - down.x) > GetSystemMetrics(SM_CXDRAG) || abs(p.y - down.y) > GetSystemMetrics(SM_CYDRAG)))
        drag = true;
    schedule();
}
void Dock::wheel(POINT pt, int delta) {
    if (!c.wheel || model.modal || external || held >= 0 || middleHeld >= 0 || !wanted || model.keyboard)
        return;
    hover(pt);
    if (over < 0 || over == l.more || over == library)
        return;
    vector<HWND> windows;
    model.eachWindow(over, [&](auto& w) { windows.push_back(w.h); });
    if (windows.size() < 2)
        return;
    if (wheelTile != over || seconds() >= model.wheelUntil) {
        wheelTile = over;
        wheelDelta = 0;
        wheelWindow = GetForegroundWindow();
    }
    model.wheelUntil = seconds() + .9;
    SetTimer(h, 11, 920, nullptr);
    wheelDelta += delta;
    int steps = wheelDelta / WHEEL_DELTA;
    if (!steps)
        return;
    wheelDelta %= WHEEL_DELTA;
    KillTimer(h, 6);
    if (label)
        ShowWindow(label, SW_HIDE);
    model.preview.close();
    model.folderStack.dismiss();
    auto at = std::find(windows.begin(), windows.end(), wheelWindow);
    int count = int(windows.size());
    int index = at == windows.end() ? (steps > 0 ? 0 : -1) : int(at - windows.begin());
    wheelWindow = windows[(index - steps % count + count) % count];
    integration::activate(wheelWindow);
    model.scan();
    schedule();
}
void Dock::switchDrop() {
    if (!external || !wanted || model.modal || dragTarget < 0 || dragTarget >= int(model.items.size()))
        return;
    vector<integration::Window> windows;
    model.eachWindow(dragTarget, [&](auto& w) { windows.push_back(w); });
    if (windows.empty())
        return;
    switched = true;
    if (windows.size() == 1) {
        integration::activate(windows.front().h);
        return;
    }
    previewWindows(dragTarget, windows, true);
    choosingDrop = true;
    dragWindow = nullptr;
    targetSince = seconds();
    SetTimer(h, 10, 40, nullptr);
}
// OLE sends DragLeave as soon as the pointer moves from the Dock to its preview.
void Dock::trackDrop() {
    POINT p{};
    GetCursorPos(&p);
    auto target = model.preview.dropWindow(p);
    if (target != dragWindow) {
        dragWindow = target;
        targetSince = seconds();
    }
    bool active = model.preview.sourceIs(h) && !model.modal &&
                  (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000);
    if (active && (external || seconds() - targetSince < (target ? .32 : .55)))
        return;
    KillTimer(h, 10);
    choosingDrop = false;
    if (model.preview.sourceIs(h))
        model.preview.close();
    if (active && target)
        integration::activate(target);
    PostMessageW(model.hub, RECHECK, 0, 0);
}
void Dock::showLabel() {
    if (model.modal || model.snipping || model.folderStack.shown() || model.appLibrary.shown() || over < 0 ||
        over >= int(sprites.size()) || (over != library && over >= int(model.items.size())) || held >= 0 ||
        middleHeld >= 0 || external || !inside || !wanted)
        return;
    // Hover must not synchronously enumerate Shell windows on the input thread.
    vector<integration::Window> handles;
    if (c.hoverPreviews && model.keyboard != h && over != l.more && over != library)
        model.eachWindow(over, [&](auto& w) { handles.push_back(w); });
    if (!handles.empty()) {
        previewWindows(over, handles, true);
        return;
    }
    model.preview.fade();
    if (!c.names && model.keyboard != h)
        return;
    auto text = over == library ? wstring(i18n::tr(L"App 资源库"))
                : over == l.more
                    ? i18n::fmt(L"更多固定项（{0}）", {std::to_wstring(c.pins.size() - over)})
                    : integration::title(model.items[over]);
    if (text.empty())
        return;
    labelText = std::move(text);
    labelAxis = l.vertical ? pointer.y : pointer.x;
    labelDigit = (model.keyboard == h && c.digits && over >= 0 && over < 9 &&
                  over < int(c.pins.size()) && over != l.more && over != library)
                     ? over + 1
                     : 0;
    labelPop = model.animate() ? Motion{0.f, 0.f} : Motion{1.f, 0.f};
    floating.drawLabel(label, h, l, sprites[over], labelText, model.dark, labelAxis, false, labelDigit,
                       labelPop.value);
    schedule();
}
RECT Dock::itemAnchor(int i) const {
    RECT anchor = l.rest;
    if (i < int(sprites.size())) {
        const auto& icon = sprites[i];
        int x = l.area.left + int(std::round(icon.x));
        int y = l.area.top + int(std::round(icon.y));
        int r = int(std::ceil(icon.size * .5f));
        if (l.vertical) {
            anchor.top = anchor.bottom = y;
            anchor.left = std::min<LONG>(anchor.left, x - r);
            anchor.right = std::max<LONG>(anchor.right, x + r);
        } else {
            anchor.left = anchor.right = x;
            anchor.top = std::min<LONG>(anchor.top, y - r);
            anchor.bottom = std::max<LONG>(anchor.bottom, y + r);
        }
    }
    return anchor;
}
void Dock::previewWindows(int i, const vector<integration::Window>& handles, bool passive) {
    model.preview.open(handles, l.mi.rcWork, itemAnchor(i), c.side, l.dpi, h, passive ? i : -1, model.animate(),
                       l.hz, {c.peek, c.middleClose});
}
void Dock::invoke(int i, Invoke action) {
    if (i < 0 || i >= int(tiles.size()) || (i != library && i >= int(model.items.size())))
        return;
    if (i == library) {
        model.preview.close();
        model.folderStack.dismiss();
        AppLibrary::Callbacks cbs;
        cbs.launch = [shared = &model](const Pin& pin) { shared->launch(shared->hub, pin); };
        cbs.pinToDock = [shared = &model](const Pin& pin) {
            if (shared->pinApp)
                shared->pinApp(pin);
        };
        cbs.isPinned = [shared = &model](const Pin& pin) {
            auto key = integration::pinKey(pin);
            return std::any_of(shared->config.pins.begin(), shared->config.pins.end(),
                               [&](const Pin& p) { return integration::pinKey(p) == key; });
        };
        cbs.onStateChanged = [hub = model.hub]() { PostMessageW(hub, RECHECK, 0, 0); };
        model.appLibrary.toggle(l.monitor, h, model.dark, model.animate(), model.visual(),
                                l.hz, l.dpi, std::move(cbs));
        schedule();
        return;
    }
    if ((action == Invoke::Click || action == Invoke::Keyboard) && model.folderStack.openedAt(h, i)) {
        model.folderStack.dismiss();
        return;
    }
    model.folderStack.dismiss();
    if (i == l.more) {
        POINT p{l.rest.left + (l.rest.right - l.rest.left) / 2,
                l.rest.top + (l.rest.bottom - l.rest.top) / 2};
        if (i < int(sprites.size())) {
            p = {LONG(sprites[i].x), LONG(sprites[i].y)};
            ClientToScreen(h, &p);
        }
        model.menu(i, p, true);
        return;
    }
    KillTimer(h, Genie::timer);
    genie.stop();
    if ((action == Invoke::Click || action == Invoke::Keyboard) && c.folderClick == FolderClick::Expand &&
        i < int(c.pins.size())) {
        const auto& pin = c.pins[i];
        auto icon = model.iconFor(i);
        fs::path folder = icon ? icon->target : integration::fileTarget(pin.path);
        if (folder.is_absolute()) {
            auto attributes = GetFileAttributesW(folder.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                model.preview.close();
                auto launch = [shared = &model](const fs::path& path) {
                    shared->launch(shared->hub, Pin{path.wstring()});
                };
                FolderStack::Options options{c.folderAction, c.folderSort, c.folderLimit, c.folderGrid,
                                             c.folderGridCols, c.folderGridOrder == 0};
                if (model.folderStack.open(h, model.hub, i, folder, l.mi.rcWork, itemAnchor(i), c.side,
                                           l.dpi, model.dark, model.animate(), options, std::move(launch))) {
                    schedule();
                    return;
                }
            }
        }
    }
    auto handles = action == Invoke::NewWindow ? vector<integration::Window>{} : model.targets(i);
    if (action == Invoke::Click && handles.size() == 1 && c.singleWindowClick == SingleWindowClick::NewWindow)
        handles.clear();
    logEvent(L"invoke matches " + std::to_wstring(handles.size()));
    if (handles.size() > 1)
        previewWindows(i, handles, false);
    else if (!handles.empty()) {
        auto target = handles.front().h;
        bool restore = IsIconic(target);
        bool minimize = (action != Invoke::Click || c.singleWindowClick == SingleWindowClick::Minimize) &&
                        !restore && target == GetForegroundWindow() &&
                        (GetWindowLongPtrW(target, GWL_STYLE) & WS_MINIMIZEBOX);
        if (c.genie && model.animate() && !model.snipping && !handles.front().tray && (restore || minimize) &&
            i < int(sprites.size())) {
            auto& icon = sprites[i];
            int x = l.area.left + int(icon.x), y = l.area.top + int(icon.y), r = int(icon.size / 2);
            if (r > 0 && genie.begin(h, target, {x - r, y - r, x + r, y + r}, c.side, restore) && restore)
                return;
        }
        if (minimize)
            ShowWindowAsync(target, SW_MINIMIZE);
        else
            integration::activate(target);
    } else {
        tiles[i].bounce = seconds();
        schedule();
        model.launch(h, model.items[i]);
    }
}
void Dock::input(UINT m, LPARAM lp) {
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (external || (m == WM_MBUTTONUP && middleHeld < 0))
        return;
    if (m == WM_MBUTTONDOWN &&
        (!c.middleLaunch || model.modal || model.snipping || removing >= 0 || held >= 0 || !wanted))
        return;
    if (model.keyboard == h) {
        if (m == WM_MOUSELEAVE) {
            tracking = false;
            return;
        }
        if (m == WM_MOUSEMOVE && held < 0) {
            // Moving the surface under a stationary pointer also generates WM_MOUSEMOVE.
            POINT cursor{};
            if (!GetCursorPos(&cursor) ||
                (abs(cursor.x - keyboardCursor.x) < 3 * l.dpi &&
                 abs(cursor.y - keyboardCursor.y) < 3 * l.dpi))
                return;
            keyboardCursor = cursor;
        }
        if (m == WM_LBUTTONUP && held < 0)
            return;
        model.repeatDelay = 0;
        KillTimer(model.hub, 14);
        if (m == WM_RBUTTONUP)
            navigate(VK_ESCAPE);
        else
            SetTimer(model.hub, 13, 15000, nullptr);
    }
    if (m != WM_MOUSEMOVE && label)
        ShowWindow(label, SW_HIDE);
    if (m == WM_MOUSELEAVE) {
        KillTimer(h, 6);
        if (!choosingDrop)
            model.preview.leave();
        wheelTile = -1;
        wheelDelta = 0;
        tracking = false;
        inside = false;
        over = -1;
        if (c.recent)
            PostMessageW(model.hub, RECHECK, 0, 0);
        schedule();
        return;
    }
    hover(p);
    if (m == WM_MBUTTONDOWN) {
        if (over >= 0 && over != l.more && over != library && PtInRect(&hit, p)) {
            middleHeld = over;
            SetCapture(h);
            KillTimer(h, 6);
            model.preview.close();
        }
        return;
    }
    if (m == WM_MBUTTONUP) {
        int from = std::exchange(middleHeld, -1);
        ReleaseCapture();
        if (from == over && from != l.more && from != library && c.middleLaunch && !model.modal &&
            !model.snipping && wanted && PtInRect(&hit, p)) {
            if (model.keyboard == h)
                navigate(VK_ESCAPE);
            invoke(from, Invoke::NewWindow);
        }
        PostMessageW(model.hub, RECHECK, 0, 0);
        return;
    }
    if (m == WM_LBUTTONDOWN || m == WM_RBUTTONUP) {
        KillTimer(h, 6);
        model.preview.close();
    }
    if (trace && (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP))
        logEvent(L"gesture " + std::to_wstring(m) + L" over " + std::to_wstring(over) + L" held " +
                 std::to_wstring(held) + L" drag " + std::to_wstring(drag));
    if (m == WM_LBUTTONDOWN && removing < 0 && middleHeld < 0) {
        held = over;
        down = p;
        drag = false;
        if (held >= 0)
            SetCapture(h);
    }
    if (m == WM_LBUTTONUP && held >= 0) {
        int from = std::exchange(held, -1);
        bool moved = std::exchange(drag, false);
        if (model.keyboard == h)
            navigate(VK_ESCAPE);
        ReleaseCapture();
        // A quick drop can arrive before the first drag frame.
        if (moved && !c.pinLock && from < int(tiles.size()))
            tiles[from].center = {float(l.vertical ? p.y : p.x), 0};
        if (moved) {
            if (!c.pinLock)
                model.move(from, dragDestination(from, p));
        } else
            invoke(from, Invoke::Click);
        PostMessageW(model.hub, RECHECK, 0, 0);
    }
    if (m == WM_RBUTTONUP && removing < 0 && middleHeld < 0) {
        ClientToScreen(h, &p);
        model.menu(over == library ? -1 : over, p, over >= 0 && over == l.more);
    }
}
LRESULT CALLBACK Dock::proc(HWND h, UINT m, WPARAM w, LPARAM lp) {
    if (m == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCTW*)lp)->lpCreateParams));
    auto d = (Dock*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!d)
        return DefWindowProcW(h, m, w, lp);
    switch (m) {
    case WM_WINDOWPOSCHANGED:
        if (d->wanted && (((WINDOWPOS*)lp)->flags & SWP_HIDEWINDOW))
            PostMessageW(d->model.hub, RECHECK, 0, 0);
        break;
    case WM_PAINT:
        d->paint();
        return 0;
    case WM_NCHITTEST:
        if (!d->wanted || d->slide * d->l.inward < 0)
            return HTTRANSPARENT;
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(h, &pt);
        d->wheel(pt, GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    }
    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_RBUTTONUP:
        d->input(m, lp);
        return 0;
    case WM_CAPTURECHANGED:
        d->held = -1;
        d->middleHeld = -1;
        d->drag = false;
        d->schedule();
        return 0;
    case FolderStack::changed:
        d->schedule();
        return 0;
    case WM_TIMER:
        if (w == 9) {
            KillTimer(h, 9);
            d->switchDrop();
        }
        if (w == 10)
            d->trackDrop();
        if (w == 11) {
            KillTimer(h, 11);
            PostMessageW(d->model.hub, RECHECK, 0, 0);
        }
        if (w == Genie::timer)
            d->genie.tick(h);
        if (w == 6) {
            KillTimer(h, 6);
            d->showLabel();
        }
        if (w == 5) {
            KillTimer(h, 5);
            PostMessageW(d->model.hub, RECHECK, 0, 0);
        }
        if (w == 4) {
            KillTimer(h, 4);
            if (!d->wanted && d->glass) {
                d->glass.reset();
                d->material = Material::Cold;
            }
        }
        if (w == 2 && d->wanted)
            d->background();
        if (w == 3 || w == 8) {
            KillTimer(h, w);
            POINT p{};
            if (GetCursorPos(&p))
                d->checkEdge(p);
        }
        return 0;
    case FRAME:
        if (d->wanted) {
            d->schedule();
            if (d->model.shareView && d->glass)
                d->glass->stop();
            logEvent(L"texture");
        }
        return 0;
    case LOST:
        if (lp != DeviceLost && d->glass) {
            // Only the desktop duplication interface is invalid. Keep the swap chain and icon cache.
            logEvent(L"capture lost");
            d->glass->discardCapture();
            d->material = Material::Flat;
        } else {
            logEvent(L"device lost " + std::to_wstring((long)w));
            d->glass.reset();
            d->material = Material::Cold;
        }
        if (d->wanted) {
            SetTimer(h, 2, lp == CaptureFailed ? 5000 : 1500, nullptr);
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
