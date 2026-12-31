#include "dock/layout.h"
#include <cstdio>
#include "drop.h"
static void expect(bool result, const char* what) {
    printf("%s %s\n", result ? "PASS" : "FAIL", what);
    if (!result)
        throw 1;
}
static HWND find(const wchar_t* name) {
    return FindWindowW(name, nullptr);
}
static PROCESS_INFORMATION child{};
static void cleanup() {
    if (child.hProcess) {
        auto hub = find(L"PrismDock.Controller");
        DWORD pid = 0;
        GetWindowThreadProcessId(hub, &pid);
        if (pid == child.dwProcessId)
            PostMessageW(hub, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(child.hProcess, 4000) != WAIT_OBJECT_0)
            TerminateProcess(child.hProcess, 2);
        CloseHandle(child.hProcess);
        CloseHandle(child.hThread);
        child = {};
    }
    for (int i = 0; i < 4; i++) {
        auto probe = find(L"PrismFlowProbe");
        if (!probe)
            break;
        PostMessageW(probe, WM_CLOSE, 0, 0);
        Sleep(120);
    }
}
static bool pointer = false;
static POINT initial{};
static void physical(HWND h, int x, int y, int dx = 0, int dy = 0) {
    POINT p{x, y};
    ClientToScreen(h, &p);
    SetCursorPos(p.x, p.y);
    Sleep(360);
    POINT cursor{};
    GetCursorPos(&cursor);
    expect(WindowFromPoint(cursor) == h, "pointer reaches intended window");
    INPUT m{};
    m.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    expect(SendInput(1, &m, sizeof m) == 1, "mouse press");
    Sleep(110);
    if (dx || dy)
        for (int k = 1; k <= 12; k++) {
            SetCursorPos(p.x + dx * k / 12, p.y + dy * k / 12);
            Sleep(18);
        }
    m.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &m, sizeof m);
    Sleep(850);
}
int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (GetModuleHandleW(L"PrismProbe.exe")) {
        std::ofstream(folder() / L"starts.log", std::ios::app) << "x";
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.lpszClassName = L"PrismFlowProbe";
        wc.hInstance = GetModuleHandleW(nullptr);
        RegisterClassW(&wc);
        HWND h = CreateWindowW(wc.lpszClassName, L"Prism Test Target", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 30,
                               30, 340, 160, nullptr, nullptr, wc.hInstance, nullptr);

        SetTimer(h, 1, 30000, nullptr);
        MSG m;
        while (IsWindow(h) && GetMessageW(&m, nullptr, 0, 0) > 0) {
            if (m.message == WM_TIMER && m.wParam == 1 && m.hwnd == h)
                break;
            DispatchMessageW(&m);
        }
        return 0;
    }
    if (find(L"PrismDock.Controller") || find(L"PrismFlowProbe")) {
        puts("Exit Prism Dock before testing.");
        return 2;
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    pointer = argc == 2 && wstring(argv[1]) == L"--pointer";
    GetCursorPos(&initial);
    struct Reset {
        ~Reset() {
            if (pointer)
                SetCursorPos(initial.x, initial.y);
        }
    } reset;
    auto temp = fs::temp_directory_path() / (L"PrismFlow-中文目录-" + std::to_wstring(GetTickCount64()));
    try {
        fs::create_directories(temp);
        auto exe = temp / L"PrismDock.exe";
        auto probe = temp / L"PrismProbe.exe";
        fs::copy_file(folder() / L"PrismDock.exe", exe);
        fs::copy_file(folder() / L"FlowTest.exe", probe);
        Config c;
        c.file = temp / L"PrismDock.ini";
        c.mode = Mode::Always;
        c.motion = true;
        c.pins = {{probe.wstring(), L"测试目标"}, {temp.wstring(), L"测试目录"}, {bin, L"回收站"}};
        expect(c.save(), "save UTF-16");
        c.load();
        expect(c.pins.size() == 3 && c.pins[0].name == L"测试目标" && c.mode == Mode::Always,
               "reload UTF-16");
        auto mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        Config crowded = c;
        crowded.pins.resize(40);
        crowded.recent = 5;
        crowded.adaptive = false;
        crowded.size = 50;
        crowded.gap = 10;
        crowded.overflow = true;
        auto fit = Layout::measure(mon, {0, 0, 1200, 900}, crowded, 1);
        expect(fit.recent == 0 && fit.more == 15 && fit.scale == 1, "overflow reserves the last slot");
        Layout l;
        for (int side = 0; side < 4; side++)
            for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
                c.side = side;
                l.init(mon, c, scale);
                auto a = l.area, w = l.mi.rcWork;
                if (a.left < w.left || a.right > w.right || a.top < w.top || a.bottom > w.bottom)
                    throw 1;
            }
        puts("PASS four side layout at 100/125/150/200%");
        c.side = 0;
        l.init(mon, c);
        auto taskbar = find(L"Shell_TrayWnd");
        auto before = bounds(taskbar);
        STARTUPINFOW si{sizeof si};
        wstring cmd = L"\"" + exe.wstring() + L"\" --trace";
        expect(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, temp.c_str(), &si,
                              &child),
               "start dock");
        Sleep(1900);
        auto h = find(L"PrismDock.Surface");
        expect(h && IsWindowVisible(h), "always visible window");
        auto send = [&](int i, int j, int dy = 0) {
            auto coord = [&](int index, int y) {
                return MAKELPARAM(int(l.span / 2 + (index - 1) * l.step), int(l.cross) + y);
            };
            if (pointer) {
                SetCursorPos(20, 20);
                Sleep(390);
                physical(h, int(l.span / 2 + (i - 1) * l.step), int(l.cross), int((j - i) * l.step), dy);
                return;
            }
            PostMessageW(h, WM_MOUSELEAVE, 0, 0);
            Sleep(380);
            // Queue the gesture together so physical cursor motion cannot interleave with a simulated drag.
            PostMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, coord(i, 0));
            PostMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, coord(j, dy));
            PostMessageW(h, WM_LBUTTONUP, 0, coord(j, dy));
            Sleep(700);
        };
        send(0, 0);
        for (int i = 0; i < 50 && !find(L"PrismFlowProbe"); i++)
            Sleep(100);
        Sleep(400);
        expect(find(L"PrismFlowProbe"), "click launches pinned process");
        auto target = find(L"PrismFlowProbe");
        DWORD cloaked = 0, pid = 0;
        DwmGetWindowAttribute(target, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        GetWindowThreadProcessId(target, &pid);
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        wchar_t path[4096]{};
        DWORD len = 4096;
        QueryFullProcessImageNameW(proc, 0, path, &len);
        CloseHandle(proc);
        printf("Probe visible %d cloaked %lu owner %p style %lx match %d title %d\n", IsWindowVisible(target),
               cloaked, GetWindow(target, GW_OWNER), GetWindowLongW(target, GWL_EXSTYLE),
               _wcsicmp(path, probe.c_str()) == 0, GetWindowTextLengthW(target));
        if (pointer) {
            ShowWindowAsync(target, SW_MINIMIZE);
            Sleep(450);
            expect(IsIconic(target), "minimize probe");
        }
        send(0, 0);
        if (pointer)
            expect(!IsIconic(target) && GetForegroundWindow() == target,
                   "restore and activate matched window");
        expect(fs::file_size(temp / L"starts.log") == 1, "second click does not start another instance");
        auto firstTarget = find(L"PrismFlowProbe");
        auto pos = MAKELPARAM(int(l.span / 2 - l.step), int(l.cross));
        PostMessageW(h, WM_MOUSELEAVE, 0, 0);
        Sleep(380);
        PostMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, pos);
        PostMessageW(h, WM_LBUTTONUP, MK_SHIFT, pos);
        Sleep(450);
        expect(fs::file_size(temp / L"starts.log") == 1, "Shift-click follows the usual single click action");
        PostMessageW(h, WM_MBUTTONDOWN, MK_MBUTTON, pos);
        PostMessageW(h, WM_MBUTTONUP, 0, pos);
        Sleep(1200);
        expect(FindWindowExW(nullptr, firstTarget, L"PrismFlowProbe", nullptr) ||
                   find(L"PrismFlowProbe") != firstTarget,
               "middle-click opens a second test window");
        send(0, 0);
        auto preview = find(L"PrismPreview");
        expect(preview && IsWindowVisible(preview), "click opens multi-window chooser");
        if (pointer)
            physical(preview, 60, 50);
        else
            PostMessageW(preview, WM_LBUTTONUP, 0, MAKELPARAM(60, 50));
        Sleep(400);
        if (pointer)
            expect(cls(GetForegroundWindow()) == L"PrismFlowProbe", "preview activates selected application");
        expect(!find(L"PrismPreview"), "selection closes chooser");
        send(0, 0);
        preview = find(L"PrismPreview");
        expect(preview && IsWindowVisible(preview), "chooser reopens with two windows");
        PostMessageW(preview, WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 50));
        PostMessageW(preview, WM_MBUTTONUP, 0, MAKELPARAM(60, 50));
        Sleep(450);
        auto remaining = find(L"PrismFlowProbe");
        expect(remaining && !FindWindowExW(nullptr, remaining, L"PrismFlowProbe", nullptr) &&
                   !find(L"PrismPreview"),
               "middle-clicking a thumbnail closes only its window");
        send(1, 1);
        auto stack = find(L"PrismDock.FolderStack");
        expect(stack && IsWindowVisible(stack), "click opens a pinned folder's fan");
        PostMessageW(stack, WM_KEYDOWN, VK_ESCAPE, 0);
        Sleep(300);
        expect(!IsWindow(stack), "Escape dismisses the folder fan");
        if (!pointer) {
            // Retry the same gesture after a failed write. A premature in-memory reorder reverses it.
            auto blocked = temp / L"PrismDock.ini.new";
            HANDLE file = CreateFileW(blocked.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            expect(file != INVALID_HANDLE_VALUE, "lock temporary profile");
            send(0, 1);
            HWND error = FindWindowW(L"#32770", L"设置未保存");
            DWORD pid{};
            GetWindowThreadProcessId(error, &pid);
            expect(pid == child.dwProcessId, "save error surfaced");
            PostMessageW(error, WM_CLOSE, 0, 0);
            for (int i = 0; i < 50 && IsWindow(error); ++i)
                Sleep(40);
            CloseHandle(file);
        }
        send(0, 1);
        c.load();
        expect(c.pins[1].path == probe.wstring(), "drag reorders and persists");
        send(1, 1, -250);
        c.load();
        expect(c.pins.size() == 2 && c.pins[0].path == temp.wstring() && fs::exists(probe),
               "drag out unpins and preserves source");
        if (pointer) {
            expect(SUCCEEDED(OleInitialize(nullptr)), "OLE init");
            auto file = temp / L"Prism-test-only.txt";
            std::ofstream(file) << "Prism test";
            l.init(mon, c);
            h = find(L"PrismDock.Surface");
            POINT binPoint{LONG(l.area.left + l.span / 2 + l.step * .5f), LONG(l.area.top + l.cross)};
            expect(shellDrop(h, binPoint, file, IDCANCEL) && fs::exists(file), "cancel test file recycling");
            expect(shellDrop(h, binPoint, file, IDOK) && !fs::exists(file), "recycle disposable test file");
            auto doc = temp / L"Prism-pin-test.txt";
            std::ofstream(doc) << "Prism pin";
            POINT folderPoint{LONG(l.area.left + l.span / 2 - l.step * .25f), LONG(l.area.top + l.cross)};
            expect(shellDrop(h, folderPoint, doc), "drop Shell item into Dock");
            c.load();
            expect(c.pins.size() == 3 && c.pins[1].path == doc.wstring() && fs::exists(doc),
                   "pin persisted and retained source");
            OleUninitialize();
        }
        auto after = bounds(taskbar);
        MONITORINFO info{sizeof info};
        GetMonitorInfoW(mon, &info);
        expect(EqualRect(&info.rcWork, &l.mi.rcWork) && EqualRect(&before, &after),
               "unchanged work area and taskbar bounds");
        cleanup();
        return 0;
    } catch (...) {
        cleanup();
        fwprintf(stderr, L"Test data %ls\n", temp.c_str());
        return 1;
    }
}
