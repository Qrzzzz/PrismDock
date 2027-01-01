#include "dock/dock.h"
#include "core/hotkey.h"
#include "shell/context_menu.h"
#include "shell/icon_batch.h"
#include "shell/jump_list.h"
#include "settings/dialogs.h"
#include <commctrl.h>
#include <wtsapi32.h>
using namespace integration;
constexpr auto controller = L"PrismDock.Controller";
constexpr UINT BINCHANGE = WM_APP + 7, SETTINGS = WM_APP + 8;
// Matched by settings/install_update.ps1 after it verifies the owner process.
constexpr UINT UPDATE_EXIT = WM_APP + 13, UPDATE_READY = WM_APP + 14;
enum Command {
    Open = 100,
    NewInstance,
    Minimize,
    Restore,
    Close,
    Unpin,
    Edit,
    Empty,
    Add,
    AddFolder,
    AddWeb,
    Apps,
    Bin,
    Settings,
    Quit,
    Desktop,
    Intelligent,
    Always,
    PinRecent,
    ExcludeRecent,
    Snapshot,
    RunAsAdministrator,
    OpenFileLocation,
    Restart
};
class App {
    static constexpr UINT EDGE_MOVE = WM_APP + 9;
    static constexpr UINT STACK_CLICK = WM_APP + 17;
    inline static HWND edgeHub{};
    inline static std::atomic<bool> edgePending{};
    inline static std::atomic<bool> watchEdge{}, watchStack{};
    std::jthread edgeThread;
    HHOOK keyboardHook{};
    static constexpr UINT UNDO_PIN = WM_APP + 16;
    HWND undoNotice{};
    Pin removedPin;
    int removedAt = -1;
    static LRESULT CALLBACK undoProc(HWND wnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
        if (msg == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (msg == WM_LBUTTONUP) {
            PostMessageW(GetWindow(wnd, GW_OWNER), UNDO_PIN, 0, LPARAM(wnd));
            return 0;
        }
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(wnd, &ps);
            RECT r{};
            GetClientRect(wnd, &r);
            SetDCBrushColor(dc, RGB(32, 36, 43));
            FillRect(dc, &r, HBRUSH(GetStockObject(DC_BRUSH)));
            int dpi = GetDpiForWindow(wnd);
            auto font = CreateFontW(-MulDiv(14, dpi, 96), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                    CLEARTYPE_QUALITY, 0, i18n::fontFace());
            auto previous = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(243, 246, 250));
            r.left = MulDiv(16, dpi, 96);
            r.right -= r.left;
            DrawTextW(dc, i18n::tr(L"已取消固定"), -1, &r, DT_SINGLELINE | DT_VCENTER);
            SetTextColor(dc, RGB(116, 195, 255));
            DrawTextW(dc, i18n::tr(L"撤销"), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
            SelectObject(dc, previous);
            DeleteObject(font);
            EndPaint(wnd, &ps);
            return 0;
        }
        return DefSubclassProc(wnd, msg, w, l);
    }
    void dismissUndo() {
        if (undoNotice)
            DestroyWindow(std::exchange(undoNotice, nullptr));
        removedAt = -1;
        removedPin = {};
    }
    void offerUndo(Pin pin, int index) {
        dismissUndo();
        if (locked || docks.empty())
            return;
        POINT p{};
        GetCursorPos(&p);
        auto mon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
        auto target = docks.front().get();
        for (auto& d : docks)
            if (d->layout().monitor == mon)
                target = d.get();
        auto& l = target->layout();
        auto r = l.rest, work = l.mi.rcWork;
        int height = int(42 * l.dpi), gap = int(14 * l.dpi);
        int width = int(180 * l.dpi);
        if (HDC dc = CreateCompatibleDC(nullptr)) {
            auto font = CreateFontW(-int(std::round(14 * l.dpi)), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET,
                                    0, 0, CLEARTYPE_QUALITY, 0, i18n::fontFace());
            auto prev = SelectObject(dc, font);
            SIZE s1{}, s2{};
            auto msgText = i18n::tr(L"已取消固定"), undoText = i18n::tr(L"撤销");
            GetTextExtentPoint32W(dc, msgText, int(wcslen(msgText)), &s1);
            GetTextExtentPoint32W(dc, undoText, int(wcslen(undoText)), &s2);
            width = std::clamp(int(s1.cx + s2.cx) + int(56 * l.dpi), int(180 * l.dpi), int(320 * l.dpi));
            SelectObject(dc, prev);
            DeleteObject(font);
            DeleteDC(dc);
        }
        int x = (r.left + r.right - width) / 2, y = (r.top + r.bottom - height) / 2;
        if (l.vertical)
            x = l.inward > 0 ? r.right + gap : r.left - gap - width;
        else
            y = l.inward > 0 ? r.bottom + gap : r.top - gap - height;
        undoNotice = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"STATIC",
                                     i18n::tr(L"已取消固定，点击撤销"), WS_POPUP | SS_NOTIFY,
                                     std::clamp(x, int(work.left), int(work.right) - width),
                                     std::clamp(y, int(work.top), int(work.bottom) - height), width, height,
                                     h, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!undoNotice)
            return;
        removedPin = std::move(pin);
        removedAt = index;
        SetWindowSubclass(undoNotice, undoProc, 0, 0);
        SetWindowRgn(undoNotice, CreateRoundRectRgn(0, 0, width + 1, height + 1, gap, gap), FALSE);
        ShowWindow(undoNotice, SW_SHOWNOACTIVATE);
        SetTimer(h, 15, 5000, nullptr);
    }
    inline static App* keyboardOwner{};
    static constexpr UINT SNIP = WM_APP + 12, NAVIGATE = WM_APP + 15;
    bool overlaySeen = false;
    bool claimed[256]{};
    bool summonPending = false;
    HWND priorForeground{};
    // This hook runs on the controller thread. Leave window work to the message loop.
    static LRESULT CALLBACK keyboardEvent(int code, WPARAM w, LPARAM l) {
        if (code == HC_ACTION && keyboardOwner) {
            auto key = reinterpret_cast<KBDLLHOOKSTRUCT*>(l)->vkCode;
            if (key < 256 && keyboardOwner->onKey(key, w == WM_KEYDOWN || w == WM_SYSKEYDOWN))
                return 1;
        }
        return CallNextHookEx(nullptr, code, w, l);
    }
    bool onKey(UINT key, bool down) {
        // The primary key and the modifiers can be released in either order.
        if (!down && (claimed[key] || key == VK_LWIN || key == VK_RWIN ||
                      (key >= VK_LSHIFT && key <= VK_RMENU)))
            model.repeatDelay = 0;
        if (claimed[key]) {
            if (!down)
                claimed[key] = false;
            else if (!model.repeatDelay && model.keyboard && key >= VK_LEFT && key <= VK_DOWN)
                PostMessageW(h, NAVIGATE, key, 0);
            return true;
        }
        if (!down || locked)
            return false;
        if (preferences && preferences->panel.listening() && GetForegroundWindow() == preferences->window) {
            if (hotkey::modifier(key))
                return false;
            claimed[key] = PostMessageW(preferences->window, settings::Panel::captureKey,
                                        (hotkey::modifiers() << 8) | key, 0) != 0;
            return claimed[key];
        }
        auto pressed = [](int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; };
        auto win = [&] { return pressed(VK_LWIN) || pressed(VK_RWIN); };
        if (key == VK_SNAPSHOT || (key == 'S' && pressed(VK_SHIFT) && win()))
            PostMessageW(h, SNIP, 0, 0);
        if (!c.shortcut || model.modal || model.snipping || model.appLibrary.shown() || removing >= 0)
            return false;
        UINT binding = hotkey::chord(c.shortcut), mods = hotkey::modifiers();
        bool summon = key == (binding & 255) && mods == (binding >> 8);
        // The hook can receive the next key before the queued summon reaches the controller.
        bool active = model.keyboard || summonPending;
        bool digit = c.digits && key >= '1' && key <= '9' &&
                     (!mods || ((summonPending || model.repeatDelay) && !(mods & ~(binding >> 8))));
        bool navigation = active && (digit || (key >= VK_LEFT && key <= VK_DOWN) ||
                                     key == VK_RETURN || key == VK_ESCAPE);
        if (auto capture = GetCapture()) {
            // The pressed tile owns this gesture. Never pass a competing selection to the foreground app.
            claimed[key] = capture == model.keyboard && (navigation || summon);
            return claimed[key];
        }
        if (summon || navigation) {
            bool start = summon && !active;
            claimed[key] = PostMessageW(h, NAVIGATE, start ? 0 : summon ? VK_RIGHT : key, summon) != 0;
            if (start)
                summonPending = claimed[key];
            model.repeatDelay = summon && claimed[key] ? 450 : 0;
            return claimed[key];
        }
        if (active && !hotkey::modifier(key))
            PostMessageW(h, NAVIGATE, VK_ESCAPE, 0);
        return false;
    }
    void monitorKeyboard(bool enabled) {
        if (enabled && !keyboardHook) {
            keyboardOwner = this;
            keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardEvent, GetModuleHandleW(nullptr), 0);
        } else if (!enabled && keyboardHook) {
            UnhookWindowsHookEx(keyboardHook);
            keyboardHook = nullptr;
            keyboardOwner = nullptr;
            std::fill_n(claimed, 256, false);
        }
    }
    void navigate(UINT key) {
        if (model.keyboard) {
            for (auto& d : docks)
                if (d->handle() == model.keyboard) {
                    d->navigate(key ? key : VK_RIGHT);
                    break;
                }
        } else if (!key && c.shortcut && !docks.empty() && !waitingIcons && !locked && !model.modal &&
                   !model.snipping && removing < 0 && !GetCapture()) {
            model.preview.close();
            POINT pt{};
            GetCursorPos(&pt);
            auto monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            auto target = docks.front().get();
            for (auto& d : docks)
                if (d->layout().monitor == monitor)
                    target = d.get();
            priorForeground = GetForegroundWindow();
            target->navigate(0);
            evaluate();
        }
        if (model.keyboard)
            SetTimer(h, 13, 15000, nullptr);
    }
    void beginSnip() {
        if (!active() || locked || model.snipping)
            return;
        model.preview.close();
        model.folderStack.close();
        model.appLibrary.close();
        if (model.keyboard)
            navigate(VK_ESCAPE);
        model.snipping = true;
        for (auto& d : docks)
            d->freezeForSnip();
        SetTimer(h, 12, 1500, nullptr);
    }
    inline static std::atomic<POINT> edgePoint{};
    // The hook must never wait for the UI thread to create a device or present a frame.
    static LRESULT CALLBACK pointerEvent(int code, WPARAM w, LPARAM l) {
        if (code == HC_ACTION) {
            auto p = reinterpret_cast<MSLLHOOKSTRUCT*>(l)->pt;
            if (w == WM_MOUSEMOVE && watchEdge) {
                edgePoint = p;
                if (!edgePending.exchange(true) && !PostMessageW(edgeHub, EDGE_MOVE, 0, 0))
                    edgePending = false;
            } else if (watchStack && (w == WM_LBUTTONDOWN || w == WM_RBUTTONDOWN || w == WM_MBUTTONDOWN ||
                                      w == WM_XBUTTONDOWN))
                PostMessageW(edgeHub, STACK_CLICK, WPARAM(INT_PTR(p.x)), LPARAM(p.y));
        }
        return CallNextHookEx(nullptr, code, w, l);
    }
    void monitorPointer(bool edge, bool stack) {
        watchEdge = edge;
        watchStack = stack;
        bool enabled = edge || stack;
        if (enabled == edgeThread.joinable())
            return;
        if (!enabled) {
            edgeThread = {};
            edgePending = false;
            return;
        }
        edgeHub = h;
        edgeThread = std::jthread([](std::stop_token stop) {
            MSG msg{};
            PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE); // Create the queue before allowing a stop.
            std::stop_callback quit(stop,
                                    [id = GetCurrentThreadId()] { PostThreadMessageW(id, WM_QUIT, 0, 0); });
            auto hook = SetWindowsHookExW(WH_MOUSE_LL, pointerEvent, GetModuleHandleW(nullptr), 0);
            if (!hook) {
                logEvent(L"edge hook unavailable");
                return;
            }
            while (GetMessageW(&msg, nullptr, 0, 0) > 0)
                DispatchMessageW(&msg);
            UnhookWindowsHookEx(hook);
        });
    }
    Model model;
    std::unique_ptr<settings::Dialog> preferences;
    Config& c = model.config;
    vector<std::unique_ptr<Dock>> docks;
    vector<HMONITOR> monitors;
    Loader loader;
    HWND h{};
    NOTIFYICONDATAW tray{};
    UINT restart = RegisterWindowMessageW(L"TaskbarCreated");
    ULONG binWatch = 0;
    int removing = -1, recentLimit{};
    bool locked = false, pendingReset = false, queued = false, waitingIcons = false, relaunch = false;
    bool active() const {
        return std::any_of(docks.begin(), docks.end(), [](auto& d) { return d->displayed(); });
    }
    void addTray() {
        tray.cbSize = sizeof tray;
        tray.hWnd = h;
        tray.uID = 1;
        tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        tray.uCallbackMessage = TRAY;
        tray.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        if (!tray.hIcon)
            tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcscpy_s(tray.szTip, L"PrismDock");
        Shell_NotifyIconW(NIM_ADD, &tray);
    }
    void theme() {
        DWORD light = 1, len = sizeof light;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &len);
        int style = model.visual().theme;
        model.dark = style == 2 || (!style && !light);
        BOOL enabled = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
        model.systemMotion = enabled != FALSE;
    }
    bool commit(Config next) {
        if (!next.save()) {
            bool modal = std::exchange(model.modal, true);
            MessageBoxW(h, i18n::tr(L"无法写入 PrismDock.ini，已保留原设置。请检查文件夹的写入权限后重试。"),
                        i18n::tr(L"设置未保存"), MB_ICONERROR);
            model.modal = modal;
            return false;
        }
        c = std::move(next);
        return true;
    }
    void rebuild(bool applyingSettings = false) {
        logEvent(L"rebuild");
        // Settings are modeless. A session change must still release or restore the surfaces.
        if (!applyingSettings && model.modal && !(preferences && (locked || docks.empty()))) {
            pendingReset = true;
            return;
        }
        pendingReset = false;
        model.preview.close();
        model.folderStack.close();
        model.appLibrary.close();
        // First show starts with icons in place, after the short-lived Shell batch.
        waitingIcons = docks.empty() && !locked;
        if (waitingIcons)
            SetTimer(h, 11, 400, nullptr);
        model.keyboard = nullptr;
        summonPending = false;
        model.repeatDelay = 0;
        docks.clear();
        model.items = c.pins;
        model.running.clear();
        model.icons.clear();
        model.lastTasks.clear();
        model.wheelUntil = 0;
        watch::trackTitles = !locked && c.progress;
        if (locked) {
            dismissUndo();
            monitorPointer(false, false);
            monitorKeyboard(false);
            return;
        }
        auto selected = Layout::displays(c, &monitors);
        recentLimit = Layout::limits(c, selected).recent;
        refreshRecent(true);
        theme();
        for (auto m : selected)
            docks.push_back(std::make_unique<Dock>(model, m));
        evaluate();
        if (active() || recentLimit)
            loader.requestScan(model.needIds());
    }
    void refreshRecent(bool force = false) {
        if (locked)
            return;
        if (!force && (!recentLimit || removing >= 0 || model.modal || model.preview.shown() ||
                       model.folderStack.shown() ||
                       std::any_of(docks.begin(), docks.end(), [](auto& d) { return d->interacting(); })))
            return;
        auto next = model.recent.collect(c, model.icons, model.lastTasks, recentLimit);
        bool changed = !std::equal(next.begin(), next.end(), model.items.begin(), model.items.end(),
                                   [](auto& a, auto& b) { return a.path == b.path; });
        model.items = std::move(next);
        if (changed || force) {
            loader.request(model.items);
            for (auto& d : docks)
                d->reorder();
        }
    }
    void scan() {
        if (active())
            loader.requestScan(model.needIds());
    }
    void applyScan() {
        auto tasks = loader.takeScan();
        // Activating a window changes Z order. Preserve the visible sequence during a wheel gesture.
        if (seconds() < model.wheelUntil) {
            std::unordered_map<HWND, size_t> order;
            for (size_t i = 0; i < model.lastTasks.size(); ++i)
                order[model.lastTasks[i].h] = i + 1;
            for (auto& task : tasks)
                order.try_emplace(task.h, model.lastTasks.size() + 1);
            std::stable_sort(tasks.begin(), tasks.end(),
                             [&](auto& a, auto& b) { return order.at(a.h) < order.at(b.h); });
        }
        model.lastTasks = std::move(tasks);
        if (locked) {
            model.lastTasks.clear();
            return;
        }
        if (model.snipping)
            return;
        refreshRecent();
        if (!active())
            return;
        updateIndicators();
    }
    bool statusPending = false;
    void updateIndicators() {
        auto old = std::move(model.running);
        model.scan();
        if (old != model.running)
            for (auto& d : docks)
                if (d->displayed())
                    d->schedule();
    }
    void evaluate(bool snipTimeout = false) {
        if (waitingIcons)
            return;
        if (active() && watch::snippingOverlay(GetForegroundWindow())) {
            beginSnip();
            overlaySeen = true;
            return;
        }
        if (model.snipping && !overlaySeen && !snipTimeout)
            return;
        bool resume = std::exchange(model.snipping, false);
        overlaySeen = false;
        bool was = active();
        for (auto& d : docks) {
            if (resume)
                d->sharingChanged();
            else
                d->evaluate();
        }
        monitorKeyboard((active() || c.shortcut || preferences) && !locked);
        bool edge = !locked && c.mode == Mode::Intelligent && c.edge &&
                    std::any_of(docks.begin(), docks.end(),
                                [](auto& d) { return !d->displayed() || d->edgeActive(); });
        monitorPointer(edge, !locked && model.folderStack.shown());
        if (!was && active())
            SetTimer(h, 4, 60, nullptr);
    }
    void update(bool resize) {
        model.folderStack.close();
        model.items = c.pins;
        if (resize)
            recentLimit = Layout::limits(c, Layout::displays(c)).recent;
        // Keep the current surface for drops that fit its animation margin.
        if (resize && std::any_of(docks.begin(), docks.end(), [&](auto& d) {
                auto& l = d->layout();
                float required = (c.pins.size() + recentLimit + (c.appLibrary ? 1 : 0) - 1) * l.step +
                                 2.15f * l.icon + 2 * l.pad + (recentLimit ? 18 * l.dpi : 0);
                auto fit = Layout::measure(l.monitor, l.mi.rcWork, c);
                return fit.more != l.more || fit.scale * fit.logical != l.icon ||
                       d->hasLibrary() != c.appLibrary || required > l.span ||
                       l.span - required > 3 * l.step;
            })) {
            model.icons.clear();
            model.running.clear();
            for (auto& d : docks)
                d->reorder();
            PostMessageW(h, RESETDOCK, 0, 0);
        } else {
            refreshRecent(true);
            for (auto& d : docks)
                d->schedule();
        }
    }
    void replacePins(vector<Pin> pins) {
        if (pins == c.pins)
            return;
        if (integration::desktopBinHidden() && !integration::ensureBin(pins)) {
            MessageBoxW(h, i18n::tr(L"请为已隐藏的桌面回收站保留一个固定位置。"), i18n::tr(L"无法保存固定项"), MB_ICONWARNING);
            return;
        }
        Config next = c;
        next.pins = std::move(pins);
        if (next.pins.size() > c.pins.size() && !Layout::confirm(h, next))
            return;
        if (commit(std::move(next)))
            update(true);
    }
    void add(vector<Pin> pins, int position = -1) {
        auto next = c.pins;
        std::set<PinKey> seen;
        for (auto& pin : next)
            seen.insert(pinKey(pin));
        if (position < 0 || position > int(next.size()))
            position = int(next.size());
        for (auto& pin : pins) {
            if (pin.path.empty())
                continue;
            if (!resolveShortcut(pin)) {
                MessageBoxW(h, i18n::tr(L"无法读取快捷方式的原始目标。请直接拖入目标文件或应用。"), i18n::tr(L"未添加固定项"),
                            MB_ICONWARNING);
                return;
            }
            if (!seen.insert(pinKey(pin)).second)
                continue;
            if (next.size() >= 256) {
                MessageBoxW(h, i18n::tr(L"最多可固定 256 项。请先取消固定部分项目。"), i18n::tr(L"未添加固定项"), MB_ICONWARNING);
                return;
            }
            next.insert(next.begin() + position++, std::move(pin));
        }
        replacePins(std::move(next));
    }
    void removePin(int i) {
        Config next = c;
        auto removed = next.pins[i];
        next.pins.erase(next.pins.begin() + i);
        if (commit(std::move(next))) {
            update(true);
            offerUndo(std::move(removed), i);
        } else
            for (auto& d : docks)
                d->reorder(); // Restore the tile after a failed animated removal.
    }
    void move(int i, int j) {
        if (removing >= 0)
            return;
        if (i < 0 || i >= int(model.items.size()))
            return;
        if (i >= int(c.pins.size())) {
            if (j >= 0)
                add({model.items[i]}, j);
            return;
        }
        if (i == j)
            return;
        if (j < 0) {
            if (c.pins.size() == 1 || (c.pins[i].path == bin && integration::desktopBinHidden()))
                return;
            if (model.animate() && active()) {
                removing = i;
                for (auto& d : docks)
                    d->unpin(i);
                SetTimer(h, 7, 275, nullptr);
            } else
                removePin(i);
            return;
        }
        if (j >= int(c.pins.size()))
            return;
        auto shift = [i, j](auto& items) {
            if (int(items.size()) <= std::max(i, j))
                return;
            auto item = std::move(items[i]);
            items.erase(items.begin() + i);
            items.insert(items.begin() + j, std::move(item));
        };
        Config next = c;
        shift(next.pins);
        if (!commit(std::move(next)))
            return;
        shift(model.icons);
        shift(model.running);
        update(false);
    }
    void command(int id, int index = -1) {
        if (id == Settings) {
            model.preview.close();
            model.folderStack.close();
            model.appLibrary.close();
            preferences.reset(new settings::Dialog{c});
            auto& dialog = *preferences;
            for (auto m : monitors) {
                MONITORINFOEXW mi{};
                mi.cbSize = sizeof mi;
                GetMonitorInfoW(m, &mi);
                dialog.monitors.emplace_back(mi.szDevice);
            }
            logEvent(L"settings open");
            if (!dialog.show(h))
                preferences.reset();
            if (preferences && !locked)
                monitorKeyboard(true);
            logEvent(preferences ? L"settings shown" : L"settings failed");
            return;
        }
        settings::Dialog dialog{c};
        if (id == ExcludeRecent && index >= int(c.pins.size()) && index < int(model.items.size())) {
            Config next = c;
            next.excluded.push_back(model.items[index].path);
            if (!commit(std::move(next)))
                return;
            refreshRecent(true);
            model.scan();
            return;
        }
        if (id == PinRecent && index >= int(c.pins.size()) && index < int(model.items.size())) {
            add({model.items[index]});
            return;
        }
        if (id == Snapshot) {
            model.shareView = !model.shareView;
            if (model.shareView)
                SetTimer(h, 10, 30000, nullptr);
            else
                KillTimer(h, 10);
            for (auto& d : docks)
                d->sharingChanged();
        }
        if (id == Restart) {
            relaunch = true;
            PostMessageW(h, WM_CLOSE, 0, 0);
        }
        if (id == Quit)
            PostMessageW(h, WM_CLOSE, 0, 0);
        if (id >= Desktop && id <= Always) {
            Config next = c;
            next.mode = Mode(id - Desktop);
            if (commit(std::move(next)))
                pendingReset = true;
        }
        if (id == AddWeb && dialog.open(h, 105))
            add({std::move(dialog.pin)});
        if (id == Add || id == AddFolder)
            add({Pin{settings::choose(h, id == AddFolder)}});
        if (id == Apps && dialog.open(h, 103))
            replacePins(std::move(dialog.selectedPins));
        if (id == Bin)
            add({Pin{bin, i18n::tr(L"回收站")}});
        if (index >= 0 && index < int(model.items.size()) && id == Open) {
            auto targets = model.targets(index);
            if (targets.empty())
                model.launch(h, model.items[index]);
            else
                activate(targets.front().h);
            return;
        }
        if (index < 0 || index >= int(c.pins.size()))
            return;
        auto p = c.pins[index];
        if (id == RunAsAdministrator || id == OpenFileLocation) {
            auto actions = fileActions(p);
            if (id == RunAsAdministrator) {
                auto result = actions.administrator ? launchAsAdministrator(h, p) : E_FAIL;
                if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
                    MessageBoxW(h, i18n::tr(L"无法以管理员身份启动该程序。"), L"PrismDock", MB_ICONWARNING);
            } else if (actions.location.empty() || !openFileLocation(actions.location))
                MessageBoxW(h, i18n::tr(L"无法在资源管理器中定位该项目。"), L"PrismDock", MB_ICONWARNING);
            return;
        }
        if (id == Edit) {
            dialog.pin = p;
            // Detach older shortcuts from their source files on save.
            resolveShortcut(dialog.pin);
            if (dialog.open(h, isWeb(dialog.pin.path) ? 105 : 102)) {
                Config next = c;
                next.pins[index] = std::move(dialog.pin);
                if (commit(std::move(next)))
                    update(false);
            }
        }
        if (id == Unpin)
            move(index, -1);
        if (id == Empty && p.path == bin)
            SHEmptyRecycleBinW(h, nullptr, 0);
        if (id == NewInstance)
            model.launch(h, p);
        if (id >= Minimize && id <= Close) {
            for (auto& target : model.targets(index)) {
                HWND win = target.h;
                if (id == Minimize)
                    ShowWindowAsync(win, SW_MINIMIZE);
                if (id == Restore)
                    activate(win);
                if (id == Close)
                    PostMessageW(win, WM_CLOSE, 0, 0);
            }
        }
    }
    void done() {
        if (preferences)
            return;
        model.modal = false;
        PostMessageW(h, pendingReset ? RESETDOCK : RECHECK, 0, 0);
    }
    void menu(int index, POINT p, bool overflow) {
        if (model.modal || removing >= 0)
            return;
        model.modal = true;
        model.folderStack.close();
        model.appLibrary.dismiss();
        logEvent(L"menu requested");
        auto root = CreatePopupMenu();
        auto m = root;
        ShellMenu native;
        jump::List jumps;
        bool icon = index >= 0 && index < int(model.items.size());
        bool pinned = icon && index < int(c.pins.size());
        auto row = [&](UINT_PTR id, wstring label, UINT style = 0, HMENU parent = nullptr) {
            for (size_t offset = 0; (offset = label.find(L'&', offset)) != wstring::npos; offset += 2)
                label.insert(offset, 1, L'&');
            AppendMenuW(parent ? parent : m, MF_STRING | style, id, label.c_str());
        };
        if (overflow) {
            for (int i = index; i < int(c.pins.size()); ++i)
                row(i + 1, title(c.pins[i], true));
            SetForegroundWindow(h);
            int selected = native.track(h, root, p);
            DestroyMenu(root);
            PostMessageW(h, WM_NULL, 0, 0);
            if (selected)
                command(Open, selected - 1);
            done();
            return;
        }
        auto sep = [&] { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
        constexpr int chooseWindow = 1000;
        vector<Window> choices;
        if (icon) {
            choices = model.targets(index);
            auto name = title(model.items[index], true);
            if (choices.size() > 1) {
                auto submenu = CreatePopupMenu();
                for (size_t i = 0; i < choices.size(); ++i) {
                    auto caption = windowCaption(choices[i]);
                    if (!caption.detail.empty())
                        caption.name += L"  ·  " + caption.detail;
                    row(chooseWindow + i, caption.name, 0, submenu);
                }
                row(UINT_PTR(submenu), name, MF_POPUP);
            } else {
                row(Open, name);
                SetMenuDefaultItem(m, Open, FALSE);
            }
        }
        if (pinned) {
            auto& pin = c.pins[index];
            if (pin.path == bin)
                row(Empty, i18n::tr(L"清空回收站…"), loader.binState == 1 ? 0 : MF_GRAYED);
            else if (!choices.empty()) {
                auto windows = CreatePopupMenu();
                row(NewInstance, i18n::tr(L"新建窗口"), 0, windows);
                row(Minimize, i18n::tr(L"最小化所有窗口"), 0, windows);
                row(Restore, i18n::tr(L"还原所有窗口"), 0, windows);
                row(Close, i18n::tr(L"关闭所有窗口"), 0, windows);
                row(UINT_PTR(windows), i18n::tr(L"窗口操作"), MF_POPUP);
            }
            auto actions = fileActions(pin);
            if (actions.administrator)
                row(RunAsAdministrator, i18n::tr(L"以管理员身份运行"));
            if (!actions.location.empty())
                row(OpenFileLocation, i18n::tr(L"打开文件所在位置"));
        }
        if (icon && c.compactMenu) {
            sep();
            const auto& pin = model.items[index];
            jumps.append(root, loader.jumpAppId(pin, model.iconFor(index), choices));
            native.append(root, pin);
            auto dockMenu = CreatePopupMenu();
            row(UINT_PTR(dockMenu), L"PrismDock", MF_POPUP);
            m = dockMenu;
        } else if (pinned) {
            sep();
        }
        if (pinned) {
            auto& pin = c.pins[index];
            row(Edit, isWeb(pin.path) ? i18n::tr(L"编辑网页…") : i18n::tr(L"编辑名称和图标…"));
            bool lockedBin = pin.path == bin && integration::desktopBinHidden();
            row(Unpin, lockedBin ? i18n::tr(L"显示桌面回收站后可取消固定") : i18n::tr(L"取消固定"),
                c.pins.size() > 1 && !lockedBin ? 0 : MF_GRAYED);
            sep();
        }
        if (icon && !pinned) {
            row(PinRecent, i18n::tr(L"固定到程序坞"));
            row(ExcludeRecent, i18n::tr(L"不在最近使用中显示"));
            sep();
        }
        row(Apps, i18n::tr(L"管理固定项…"));
        row(Add, i18n::tr(L"固定文件或快捷方式…"));
        row(AddFolder, i18n::tr(L"固定文件夹…"));
        row(AddWeb, i18n::tr(L"固定网页…"));
        if (std::none_of(c.pins.begin(), c.pins.end(), [](auto& a) { return a.path == bin; }))
            row(Bin, i18n::tr(L"固定回收站"));
        sep();
        for (int i = 0; i < 3; i++)
            row(Desktop + i, std::array{i18n::tr(L"仅在桌面显示"), i18n::tr(L"智能隐藏"), i18n::tr(L"始终显示")}[i],
                int(c.mode) == i ? MF_CHECKED : 0);
        sep();
        row(Snapshot, model.shareView ? i18n::tr(L"结束截图模式") : i18n::tr(L"截图模式（30 秒）"));
        row(Settings, i18n::tr(L"设置…"));
        row(Restart, i18n::tr(L"重启"));
        row(Quit, i18n::tr(L"退出"));
        SetForegroundWindow(h);
        logEvent(L"menu open");
        int id = native.track(h, root, p);
        DestroyMenu(root);
        PostMessageW(h, WM_NULL, 0, 0);
        if (jumps.invoke(h, id)) {
            done();
            return;
        }
        if (id >= chooseWindow && id - chooseWindow < int(choices.size())) {
            auto& choice = choices[id - chooseWindow];
            for (auto& current : model.targets(index))
                if (current.h == choice.h && samePath(current.folder, choice.folder))
                    activate(current.h);
        } else
            command(id, index);
        done();
    }
    LRESULT handle(UINT m, WPARAM w, LPARAM l) {
        if (m == restart) {
            addTray();
            PostMessageW(h, RESETDOCK, 0, 0);
            return 0;
        }
        switch (m) {
        case UNDO_PIN:
            if (undoNotice && HWND(l) == undoNotice && !locked && !model.modal && removing < 0) {
                auto pin = std::move(removedPin);
                int pos = removedAt;
                dismissUndo();
                model.modal = true;
                add({std::move(pin)}, pos);
                done();
            }
            return 0;
        case NAVIGATE:
            if (!w && !std::exchange(summonPending, false))
                return 0;
            if (model.keyboard) {
                // Posted navigation can overtake a physical click still in the input queue.
                MSG click{};
                if (GetCapture() == model.keyboard ||
                    PeekMessageW(&click, model.keyboard, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
                    return 0;
            }
            navigate(UINT(w));
            if (l && model.keyboard && model.repeatDelay)
                SetTimer(h, 14, model.repeatDelay, nullptr);
            return 0;
        case SNIP:
            beginSnip();
            return 0;
        case UPDATE_READY:
            return locked || (!waitingIcons && !docks.empty());
        case UPDATE_EXIT:
            if (GetCapture() || removing >= 0 ||
                (model.modal && (!preferences || !IsWindowEnabled(preferences->window) ||
                                 preferences->modified(preferences->window))))
                return FALSE;
            PostQuitMessage(0);
            return TRUE;
        case WM_CLOSE:
            logEvent(L"close");
            PostQuitMessage(0);
            return 0;
        case WM_ENDSESSION:
            if (w)
                PostQuitMessage(0);
            return 0;
        case settings::Dialog::previewChanged:
            if (preferences && preferences->window == HWND(l)) {
                auto next = preferences->visual(HWND(l));
                if (next != model.visual()) {
                    bool geometry = !next.sameLayout(model.visual());
                    bool first = !model.settingsVisual;
                    model.settingsVisual = next;
                    theme();
                    for (auto& d : docks)
                        d->updateVisual(geometry, first);
                    if (!locked)
                        evaluate();
                }
            }
            return 0;
        case settings::Dialog::imported:
            if (preferences && preferences->window == HWND(l)) {
                i18n::set(c.language);
                model.settingsVisual.reset();
                rebuild(true);
            }
            return 0;
        case settings::Dialog::closed:
            i18n::set(c.language);
            if (w == IDOK)
                pendingReset |= preferences->layoutChanged;
            if (auto preview = std::exchange(model.settingsVisual, {}); !pendingReset) {
                theme();
                for (auto& d : docks)
                    if (preview)
                        d->updateVisual(!preview->sameLayout(c), true);
                    else if (w == IDOK)
                        d->schedule();
            }
            preferences.reset();
            done();
            return 0;
        case SETTINGS:
            if (preferences && preferences->window) {
                SetForegroundWindow(GetLastActivePopup(preferences->window));
            } else if (!model.modal && removing < 0) {
                model.modal = true;
                command(Settings);
                done();
            }
            return 0;
        case WM_WTSSESSION_CHANGE:
            if (w == WTS_SESSION_LOCK || w == WTS_SESSION_UNLOCK) {
                locked = w == WTS_SESSION_LOCK;
                PostMessageW(h, RESETDOCK, 0, 0);
            }
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            logEvent(L"configuration " + std::to_wstring(m) + L" " + std::to_wstring(w));
            SetTimer(h, 5, 240, nullptr);
            return 0;
        case RESETDOCK:
            rebuild();
            return 0;
        case RECHECK:
            if (w == EVENT_OBJECT_NAMECHANGE && l) {
                if (!statusPending && active() && !model.snipping && watch::trackTitles)
                    statusPending = SetTimer(h, 16, 200, nullptr) != 0;
                return 0;
            }
            if (model.keyboard && (model.modal || GetForegroundWindow() != priorForeground))
                navigate(VK_ESCAPE);
            if (w == EVENT_SYSTEM_FOREGROUND || !w || w == EVENT_SYSTEM_DESKTOPSWITCH ||
                w == EVENT_SYSTEM_MINIMIZEEND || w == EVENT_SYSTEM_SWITCHEND) {
                evaluate();
                SetTimer(h, 1, 120, nullptr);
                SetTimer(h, 8, 520, nullptr);
                if (w == EVENT_SYSTEM_FOREGROUND) {
                    auto fg = GetForegroundWindow();
                    wchar_t caption[16]{};
                    if (!own(fg) && GetWindowTextW(fg, caption, 16)) {
                        wstring name(caption);
                        if (name == L"QQ")
                            model.lastQQ = fg;
                        if (name == L"微信" || name == L"Weixin" || name == L"WeChat")
                            model.lastWeixin = fg;
                    }
                }
                if (w == EVENT_SYSTEM_FOREGROUND && recentLimit)
                    SetTimer(h, 9, 220, nullptr);
            } else if (!queued) {
                queued = true;
                SetTimer(h, 1, 40, nullptr);
            }
            if (w == EVENT_OBJECT_NAMECHANGE && recentLimit && !active())
                SetTimer(h, 9, 160, nullptr);
            if (w != EVENT_OBJECT_LOCATIONCHANGE && active())
                SetTimer(h, 4, 140, nullptr);
            return 0;
        case WM_TIMER:
            KillTimer(h, w);
            if (w == 16) {
                statusPending = false;
                if (active() && !model.snipping && watch::trackTitles)
                    updateIndicators();
            }
            if (w == 15)
                dismissUndo();
            if (w == 14 && model.repeatDelay && model.keyboard && !locked && !model.modal && !model.snipping &&
                !GetCapture() && GetForegroundWindow() == priorForeground) {
                model.repeatDelay = std::max(110u, model.repeatDelay * 3 / 4);
                SetTimer(h, 14, model.repeatDelay, nullptr);
                navigate(VK_RIGHT);
            }
            if (w == 13 && model.keyboard)
                navigate(VK_ESCAPE);
            if (w == 12 && model.snipping) {
                evaluate(true);
                if (model.snipping)
                    SetTimer(h, 12, 1000, nullptr);
            }
            if (w == 11 && waitingIcons) {
                waitingIcons = false;
                evaluate();
                scan();
            }
            if (w == 7 && removing >= 0) {
                int i = std::exchange(removing, -1);
                if (i < int(c.pins.size()))
                    removePin(i);
            }
            if (w == 8) {
                evaluate();
                if (model.snipping || model.appLibrary.shown())
                    return 0;
                for (auto& d : docks)
                    if (d->displayed() && !model.modal && !model.preview.shown() && !d->interacting()) {
                        auto r = d->layout().rest;
                        POINT center{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
                        if (!own(WindowFromPoint(center)))
                            SetWindowPos(d->handle(), HWND_TOPMOST, 0, 0, 0, 0,
                                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    }
            }
            if (w == 9 && !locked && recentLimit && !active())
                loader.requestScan(model.needIds());
            if (w == 10 && model.shareView)
                command(Snapshot);
            if (w == 1) {
                queued = false;
                evaluate();
            }
            if (w == 4)
                scan();
            if (w == 5)
                rebuild();
            if (w == 6)
                loader.refreshBin();
            return 0;
        case TASKS_READY:
            applyScan();
            return 0;
        case ICONS:
            if (w == 1) {
                auto icon = loader.takeDrag();
                for (auto& d : docks)
                    d->dragPreview(icon);
                return 0;
            }
            if (loader.take(model.icons)) {
                if (waitingIcons) {
                    waitingIcons = false;
                    KillTimer(h, 11);
                    evaluate();
                }
                logEvent(L"icons " + std::to_wstring(model.icons.size()));
                for (auto& d : docks)
                    d->schedule();
                scan();
            }
            return 0;
        case BINCHANGE:
            SetTimer(h, 6, 300, nullptr);
            return 0;
        case TRAY: {
            if (l == WM_RBUTTONUP && preferences) {
                PostMessageW(h, SETTINGS, 0, 0);
                return 0;
            }
            if (l == WM_RBUTTONUP) {
                POINT p{};
                if (GetCursorPos(&p))
                    menu(-1, p, false);
            }
            if (l == WM_LBUTTONUP)
                PostMessageW(h, SETTINGS, 0, 0);
            return 0;
        }
        case EDGE_MOVE: {
            edgePending = false;
            if (!watchEdge || locked)
                return 0;
            POINT p = edgePoint.load();
            for (auto& d : docks)
                if (!d->displayed() || d->edgeActive())
                    d->checkEdge(p);
            break;
        }
        case STACK_CLICK:
            model.folderStack.outsideClick({LONG(INT_PTR(w)), LONG(l)});
            return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE) {
            auto app = (App*)((CREATESTRUCTW*)l)->lpCreateParams;
            app->h = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(app));
        }
        auto self = (App*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!self)
            return DefWindowProcW(h, m, w, l);
        try {
            return self->handle(m, w, l);
        } catch (...) {
            logEvent(L"controller exception");
            PostQuitMessage(2);
            return 0;
        }
    }

  public:
    bool relaunchRequested() const { return relaunch; }
    int run(HINSTANCE instance, bool settings) {
        bool firstRun = GetFileAttributesW(c.file.c_str()) == INVALID_FILE_ATTRIBUTES &&
                        GetLastError() == ERROR_FILE_NOT_FOUND;
        i18n::set(Language::Auto);
        c.load();
        i18n::set(c.language);
        if (integration::desktopBinHidden())
            integration::ensureBin(c.pins);
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.lpszClassName = controller;
        wc.lpfnWndProc = proc;
        RegisterClassW(&wc);
        model.hub = CreateWindowExW(WS_EX_TOOLWINDOW, controller, L"Prism Dock", WS_POPUP, 0, 0, 0, 0,
                                    nullptr, nullptr, instance, this);
        if (!model.hub)
            return 1;
        if (firstRun && c.save() && !startup()) {
            if (startup(true, true)) {
                if (MessageBoxW(h,
                                i18n::tr(L"已开启登录时自动启动 PrismDock。以后可在「设置 → 常规」中更改。\n\n保留开机自启动吗？"),
                                i18n::tr(L"欢迎使用 PrismDock"), MB_YESNO | MB_ICONINFORMATION) == IDNO &&
                    !startup(true, false))
                    MessageBoxW(h, i18n::tr(L"无法关闭自启动，请在「设置 → 常规」中重试。"), L"PrismDock",
                                MB_ICONWARNING);
            } else
                MessageBoxW(h, i18n::tr(L"无法开启自启动，可在「设置 → 常规」中重试。"), L"PrismDock", MB_ICONWARNING);
        }
        model.move = [this](int i, int j) {
            if (!model.modal)
                move(i, j);
        };
        model.drop = [this](vector<wstring> paths, bool trash, int position) {
            if (model.modal || removing >= 0)
                return;
            model.modal = true;
            if (trash) {
                recycle(h, paths);
            } else {
                vector<Pin> pins;
                pins.reserve(paths.size());
                for (auto& path : paths)
                    pins.push_back({std::move(path)});
                add(std::move(pins), position);
            }
            done();
        };
        model.menu = [this](int i, POINT p, bool more) { menu(i, p, more); };
        model.pinApp = [this](Pin pin) { add({std::move(pin)}); };
        // A start during an existing lock does not produce a new WTS_SESSION_LOCK event.
        if (WTSRegisterSessionNotification(h, NOTIFY_FOR_THIS_SESSION)) {
            WTSINFOEXW* session = nullptr;
            DWORD bytes = 0;
            if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                            reinterpret_cast<LPWSTR*>(&session), &bytes)) {
                locked = session->Level == 1 &&
                         session->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
                WTSFreeMemory(session);
            }
        }
        addTray();
        watch::start(h);
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, 0, nullptr, &pidl))) {
            SHChangeNotifyEntry entry{pidl, TRUE};
            binWatch = SHChangeNotifyRegister(h, SHCNRF_ShellLevel | SHCNRF_InterruptLevel, SHCNE_ALLEVENTS,
                                              BINCHANGE, 1, &entry);
            CoTaskMemFree(pidl);
        }
        model.requestDrag = [this](wstring path) { loader.requestDrag(std::move(path)); };
        loader.start(h);
        rebuild();
        if (settings)
            PostMessageW(h, SETTINGS, 0, 0);
        logEvent(L"ready");
        HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 2, TIMER_ALL_ACCESS);
        if (!timer)
            timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        MSG msg{};
        for (;;) {
            for (int i = 0; i < 128 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); i++) {
                if (msg.message == WM_QUIT) {
                    logEvent(L"quit");
                    CloseHandle(timer);
                    return int(msg.wParam);
                }
                if (preferences && preferences->window && IsDialogMessageW(preferences->window, &msg))
                    continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            double next = std::min(model.preview.advance(seconds()), model.appLibrary.advance(seconds()));
            for (auto& d : docks) {
                d->tick(seconds());
                next = std::min(next, d->deadline());
            }
            if (next >= 1e30) {
                MsgWaitForMultipleObjectsEx(0, nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                continue;
            }
            LARGE_INTEGER due{};
            due.QuadPart = (long long)((seconds() - next) * 1e7);
            if (due.QuadPart >= 0)
                continue;
            SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
            MsgWaitForMultipleObjectsEx(1, &timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    }
    ~App() {
        dismissUndo();
        if (preferences && preferences->window)
            DestroyWindow(preferences->window);
        monitorPointer(false, false);
        monitorKeyboard(false);
        model.preview.close();
        model.folderStack.close();
        model.appLibrary.close();
        docks.clear();
        watch::stop();
        if (binWatch)
            SHChangeNotifyDeregister(binWatch);
        Shell_NotifyIconW(NIM_DELETE, &tray);
        if (h) {
            WTSUnRegisterSessionNotification(h);
            DestroyWindow(h);
        }
    }
};
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (std::wstring_view(args).starts_with(L"--resolve-icons ")) {
        if (FAILED(OleInitialize(nullptr)))
            return 1;
        int result = IconBatch::run(args);
        OleUninitialize();
        return result;
    }
    HANDLE guard = CreateMutexW(nullptr, TRUE, L"Local\\PrismDock.Instance");
    if (!guard)
        return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        auto h = FindWindowW(controller, nullptr);
        if (h) {
            DWORD id;
            GetWindowThreadProcessId(h, &id);
            AllowSetForegroundWindow(id);
            PostMessageW(h, SETTINGS, 0, 0);
        }
        CloseHandle(guard);
        return 0;
    }
    IconBatch::enabled = true;
    trace = wcsstr(args, L"--trace") != nullptr;

    snapshot = wcsstr(args, L"--snapshot") != nullptr;
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    INITCOMMONCONTROLSEX cc{sizeof cc, ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&cc);
    int result = 1;
    bool relaunch = false;
    try {
        App app;
        result = app.run(inst, wcsstr(args, L"--settings") != nullptr);
        relaunch = app.relaunchRequested();
    } catch (HRESULT e) {
        logEvent(L"startup error " + std::to_wstring(e));
        MessageBoxW(nullptr, i18n::tr(L"无法初始化程序坞窗口。"), L"PrismDock", MB_ICONERROR);
    }
    OleUninitialize();
    ReleaseMutex(guard);
    CloseHandle(guard);
    if (relaunch) {
        wchar_t exe[32768]{};
        DWORD len = GetModuleFileNameW(nullptr, exe, 32768);
        if (len > 0 && len < 32768) {
            wstring cmd = L"\"" + wstring(exe, len) + L"\"";
            STARTUPINFOW si{sizeof si};
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }
    return result;
}
