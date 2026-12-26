#include "dock/layout.h"
#include <iostream>
#include <cstdio>
#include <wtsapi32.h>
// Opt-in test. Run from an unlocked interactive console. Moves the cursor, sends Win+D / Alt+Tab and creates
// a temporary Windows desktop.
static HWND probe = nullptr, dock = nullptr;
static PROCESS_INFORMATION app{};
static fs::path dir;
static Layout layout;
static Config cfg;
static POINT origin{};
static std::ofstream logFile;
static int pattern = 0;
static void require(bool ok, const char* label) {
    std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
    logFile << (ok ? "PASS " : "FAIL ") << label << std::endl;
    if (!ok)
        throw 1;
}
static void waitFor(int ms) {
    auto end = GetTickCount64() + ms;
    while (GetTickCount64() < end) {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
            throw 2;
        Sleep(8);
    }
}
static void mouseMove(int x, int y) {
    INPUT m{};
    m.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    m.mi.dx =
        MulDiv(x - GetSystemMetrics(SM_XVIRTUALSCREEN), 65535, GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1);
    m.mi.dy =
        MulDiv(y - GetSystemMetrics(SM_YVIRTUALSCREEN), 65535, GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);
    require(SendInput(1, &m, sizeof m) == 1, "send pointer movement");
    waitFor(100);
    POINT p{};
    GetCursorPos(&p);
    require(abs(p.x - x) <= 1 && abs(p.y - y) <= 1, "pointer reached target");
}
static void chord(WORD mod, WORD key) {
    INPUT seq[4]{};
    WORD keys[] = {mod, key, key, mod};
    for (int i = 0; i < 4; i++) {
        seq[i].type = INPUT_KEYBOARD;
        seq[i].ki.wVk = keys[i];
        seq[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
    }
    require(SendInput(4, seq, sizeof(INPUT)) == 4, "send keyboard shortcut");
    waitFor(1050);
}
static bool desktopKey(WORD key) {
    INPUT keys[6]{};
    WORD vk[] = {VK_LWIN, VK_CONTROL, key, key, VK_CONTROL, VK_LWIN};
    for (int i = 0; i < 6; ++i) {
        keys[i].type = INPUT_KEYBOARD;
        keys[i].ki.wVk = vk[i];
        if (i >= 3)
            keys[i].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    return SendInput(6, keys, sizeof(INPUT)) == 6;
}
static void escape() {
    INPUT keys[2]{};
    for (auto& k : keys) {
        k.type = INPUT_KEYBOARD;
        k.ki.wVk = VK_ESCAPE;
    }
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, keys, sizeof(INPUT));
    Sleep(100);
    waitFor(500);
}
static bool dockVisible();
static void checkMenu() {
    int x = (layout.rest.left + layout.rest.right) / 2, y = (layout.rest.top + layout.rest.bottom) / 2;
    mouseMove(x, y);
    waitFor(400);
    POINT p{};
    GetCursorPos(&p);
    require(WindowFromPoint(p) == dock, "actual pointer hits desktop Dock");
    INPUT clicks[2]{};
    clicks[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    clicks[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    SendInput(2, clicks, sizeof(INPUT));
    waitFor(550);
    DWORD pid = 0;
    auto menu = FindWindowW(L"#32768", nullptr);
    GetWindowThreadProcessId(menu, &pid);
    bool ok = pid == app.dwProcessId && IsWindowVisible(menu);
    bool shown = dockVisible();
    if (ok)
        escape();
    require(ok && shown, "right-click menu keeps Dock visible");
    require(dockVisible() && !IsWindowVisible(menu), "close menu without losing Dock");
    mouseMove(12, 12);
}
static void stop() {
    if (!app.hProcess)
        return;
    auto hub = FindWindowW(L"PrismDock.Controller", nullptr);
    DWORD pid = 0;
    GetWindowThreadProcessId(hub, &pid);
    if (pid == app.dwProcessId)
        PostMessageW(hub, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(app.hProcess, 3500) != WAIT_OBJECT_0)
        TerminateProcess(app.hProcess, 2);
    CloseHandle(app.hProcess);
    CloseHandle(app.hThread);
    app = {};
}
static void start(Mode mode) {
    stop();
    cfg.mode = mode;
    cfg.edge = true;
    cfg.motion = true;
    require(cfg.save(), "write sandbox settings");
    auto exe = dir / L"PrismDock.exe";
    wstring cmd = L"\"" + exe.wstring() + L"\" --trace";
    if (mode == Mode::Always && overlap(bounds(probe), layout.area))
        cmd += L" --snapshot";
    STARTUPINFOW si{sizeof si};
    require(
        CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &app),
        "start process");
    waitFor(2100);
    dock = FindWindowW(L"PrismDock.Surface", nullptr);
    require(dock, "dock HWND");
}
static bool dockVisible() {
    auto surface = FindWindowW(L"PrismDock.Surface", nullptr);
    DWORD code = 0;
    GetExitCodeProcess(app.hProcess, &code);
    std::cout << "exitCode=" << std::hex << code << std::dec
              << " hub=" << FindWindowW(L"PrismDock.Controller", nullptr) << std::endl;
    DWORD pid = 0, cloak = 0;
    GetWindowThreadProcessId(surface, &pid);
    DwmGetWindowAttribute(surface, DWMWA_CLOAKED, &cloak, sizeof cloak);
    auto fg = cls(GetForegroundWindow());
    std::cout << "hwnd=" << surface << " prior=" << dock << " visible=" << IsWindowVisible(surface)
              << " iconic=" << IsIconic(surface) << " cloaked=" << cloak
              << " fg=" << std::string(fg.begin(), fg.end()) << std::endl;
    require(surface && pid == app.dwProcessId, "current process owns Dock");
    dock = surface;
    return IsWindowVisible(dock) && !IsIconic(dock) && !cloak;
}
static void place(RECT r) {
    SetWindowPos(probe, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_SHOWWINDOW);
    if (IsIconic(probe))
        ShowWindow(probe, SW_RESTORE);
    SetForegroundWindow(probe);
    waitFor(250);
    if (GetForegroundWindow() != probe) {
        SetWindowPos(probe, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_SHOWWINDOW);
        waitFor(100);
        POINT pt{r.left + 35, r.top + 35};
        if (WindowFromPoint(pt) == probe) {
            SetCursorPos(pt.x, pt.y);
            waitFor(60);
            POINT now{};
            GetCursorPos(&now);
            if (WindowFromPoint(now) == probe) {
                INPUT click[2]{};
                click[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                click[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                SendInput(2, click, sizeof(INPUT));
            }
        }
    }
    SetWindowPos(probe, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    waitFor(600);
    auto role = cls(GetForegroundWindow());
    std::cout << "Active " << std::string(role.begin(), role.end()) << std::endl;
    require(GetForegroundWindow() == probe, "foreground test window");
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM lp) {
    if (m == WM_PAINT) {
        PAINTSTRUCT paint;
        auto dc = BeginPaint(h, &paint);
        RECT r{};
        GetClientRect(h, &r);
        HBRUSH blue = CreateSolidBrush(RGB(32, 96, 224)), orange = CreateSolidBrush(RGB(235, 80, 30));
        FillRect(dc, &r, GetSysColorBrush(COLOR_WINDOW));
        auto white = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &r, white);
        DeleteObject(white);
        for (int x = pattern; x < r.right; x += 40) {
            RECT stripe{x, 0, x + 20, r.bottom};
            FillRect(dc, &stripe, blue);
        }
        for (int y = 0; y < r.bottom; y += 28) {
            RECT stripe{0, y, r.right, y + 5};
            FillRect(dc, &stripe, orange);
        }
        DeleteObject(blue);
        DeleteObject(orange);
        EndPaint(h, &paint);
        return 0;
    }
    return DefWindowProcW(h, m, w, lp);
}
static void checkCapture() {
    require(fs::exists(dir / L"source.bmp") && fs::exists(dir / L"glass.bmp"),
            "live capture and shader readback");
    std::ifstream bmp(dir / L"source.bmp", std::ios::binary);
    BITMAPFILEHEADER head{};
    BITMAPINFOHEADER info{};
    bmp.read((char*)&head, sizeof head).read((char*)&info, sizeof info);
    require(info.biWidth == layout.area.right - layout.area.left &&
                -info.biHeight == layout.area.bottom - layout.area.top,
            "capture ROI");
    int good = 0, total = 0;
    bmp.seekg(head.bfOffBits);
    for (int y = 0; y < -info.biHeight; y++)
        for (int x = 0; x < info.biWidth; x++) {
            DWORD px = 0;
            bmp.read((char*)&px, 4);
            // Validate each stripe at its expected position even when Windows remaps the primaries.
            int red = (px >> 16) & 255, green = (px >> 8) & 255, blue = px & 255;
            bool warm = red > 190 && green < 130 && blue < 85;
            bool cool = red < 85 && green >= 45 && green < 150 && blue > 180;
            bool white = std::min({red, green, blue}) > 235;
            if ((y + 10) % 28 < 5 ? warm : ((x + 10) % 40 < 20 ? cool : white))
                good++;
            total++;
        }
    logFile << "Grid matches " << good << "/" << total << std::endl;
    std::cout << "Grid matches " << good << "/" << total << std::endl;
    require(total > 0 && good > total * .98, "no visible feedback or black occlusion in the captured ROI");
    auto frames = []() {
        std::ifstream log(dir / L"glass.log");
        int n = 0;
        std::string line;
        while (std::getline(log, line))
            if (line.find("texture") != line.npos)
                n++;
        return n;
    };
    int a = frames();
    waitFor(850);
    int b = frames();
    require(b - a <= 2, "static grid does not keep rendering");
    pattern = 10;
    InvalidateRect(probe, nullptr, TRUE);
    waitFor(700);
    require(frames() > b, "grid changed, texture updated");
}
int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FindWindowW(L"PrismDock.Controller", nullptr)) {
        puts("Exit Prism Dock first.");
        return 2;
    }
    WTSINFOEXW* session = nullptr;
    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                     (LPWSTR*)&session, &bytes)) {
        puts("SKIP: cannot verify session state.");
        return 77;
    }
    bool unlocked =
        session->Level == 1 && session->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_UNLOCK;
    WTSFreeMemory(session);
    if (!unlocked) {
        puts("SKIP: Windows session locked.");
        return 77;
    }
    auto input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS | DESKTOP_SWITCHDESKTOP);
    if (!input) {
        puts("SKIP: unlock the interactive desktop first.");
        return 77;
    }
    wchar_t name[64]{};
    DWORD len = 0;
    GetUserObjectInformationW(input, UOI_NAME, name, sizeof name, &len);
    CloseDesktop(input);
    if (_wcsicmp(name, L"Default")) {
        puts("SKIP: default desktop unavailable.");
        return 77;
    }
    puts("Interactive test moves the pointer and sends Win+D and Alt+Tab. Creates a temporary virtual "
         "desktop. Close private windows first. Press "
         "Enter to run, Esc during test to stop.");
    if (getchar() != '\n')
        return 77;
    GetCursorPos(&origin);
    int result = 1;
    CoInitialize(nullptr);
    ComPtr<IVirtualDesktopManager> desktops;
    HWND original = nullptr;
    GUID originalId{}, testId{};
    auto createProbe = []() {
        return CreateWindowExW(WS_EX_APPWINDOW, L"PrismLiveTest", L"Prism test", WS_POPUP, 0, 0, 0, 0,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    };
    try {
        dir = fs::temp_directory_path() / (L"PrismLive-" + std::to_wstring(GetTickCount64()));
        fs::create_directories(dir);
        std::wcout << dir.wstring() << std::endl;
        logFile.open(dir / L"result.log");
        fs::copy_file(folder() / L"PrismDock.exe", dir / L"PrismDock.exe");
        cfg.file = dir / L"PrismDock.ini";
        cfg.load();
        layout.init(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), cfg);
        auto r = layout.mi.rcWork, s = layout.mi.rcMonitor;
        RECT small{r.left + 20, r.top + 20, r.left + 460, r.top + 280};
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"PrismLiveTest";
        wc.hInstance = GetModuleHandleW(nullptr);
        RegisterClassW(&wc);
        probe = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Prism test", WS_POPUP, 0, 0, 0, 0,
                                nullptr, nullptr, wc.hInstance, nullptr);
        place(small);
        RECT grid = layout.area;
        InflateRect(&grid, 10, 10);
        if(argc==2&&wstring(argv[1])==L"--optics"){
            place(grid);start(Mode::Always);checkCapture();result=0;
        } else {
        if (argc < 2 || wstring(argv[1]) != L"--edge") {
            start(Mode::Desktop);
            require(!dockVisible(), "uncovered app hides Dock");
            mouseMove((s.left + s.right) / 2, s.bottom - 1);
            waitFor(750);
            require(!dockVisible(), "edge ignored in Desktop Only");
            mouseMove(s.left + 10, s.top + 10);
            chord(VK_LWIN, 'D');
            require(dockVisible(), "Win+D shows Dock");
            chord(VK_LWIN, 'D');
            require(!dockVisible(), "restore hides Dock");
            place(small);
            chord(VK_MENU, VK_TAB);
            require(GetForegroundWindow() != probe && !dockVisible(), "Alt+Tab to application hides Dock");
            place(s);
            require(!dockVisible(), "fullscreen hides Dock");
            place(small);
            start(Mode::Always);
            require(dockVisible(), "Always Visible with ordinary foreground");
            place(grid);
            waitFor(700);
            // Restart over a known background before requesting the diagnostic bitmap.
            stop();
            start(Mode::Always);
            checkCapture();
            place(s);
            require(!dockVisible(), "Always Visible yields to fullscreen");
        }
        place(small);
        start(Mode::Desktop);
        require(SUCCEEDED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL,
                                           IID_PPV_ARGS(&desktops))) &&
                    SUCCEEDED(desktops->GetWindowDesktopId(probe, &originalId)) && originalId != GUID_NULL,
                "read initial desktop ID");
        original = probe;
        require(desktopKey('D'), "create temporary desktop");
        waitFor(1450);
        probe = createProbe();
        place(small);
        require(SUCCEEDED(desktops->GetWindowDesktopId(probe, &testId)) && testId != GUID_NULL &&
                    testId != originalId,
                "distinct temporary desktop ID");
        require(!dockVisible(), "app active on new desktop");
        chord(VK_LWIN, 'D');
        require(dockVisible(), "Win+D on new desktop");
        checkMenu();
        chord(VK_LWIN, VK_TAB);
        bool inView = !dockVisible();
        escape();
        require(inView, "task view hides desktop Dock");
        if (GetForegroundWindow() == probe) {
            require(!dockVisible(), "task view returned to app and Dock remained hidden");
            chord(VK_LWIN, 'D');
        }
        require(dockVisible(), "desktop restored after task view");
        chord(VK_LWIN, 'D');
        require(!dockVisible(), "restored app on new desktop");
        place(grid);
        start(Mode::Intelligent);
        require(!dockVisible(), "covered Dock hidden");
        mouseMove((s.left + s.right) / 2, s.bottom - 1);
        waitFor(750);
        require(dockVisible(), "edge reveals Dock in Intelligent Hide");
        mouseMove(s.left + 10, s.top + 10);
        waitFor(1500);
        require(!dockVisible(), "edge reveal ends");
        place(small);
        require(dockVisible(), "uncovered Dock restored");
        result = 0;
        }
    } catch (...) {
        puts("Stopped. See the last check and sandbox logs.");
    }
    stop();
    if (original && original != probe && desktops) {
        BOOL here = FALSE;
        if (testId == GUID_NULL)
            desktops->GetWindowDesktopId(probe, &testId);
        if (testId != GUID_NULL && testId != originalId &&
            SUCCEEDED(desktops->IsWindowOnCurrentVirtualDesktop(probe, &here)) && here) {
            if (desktopKey(VK_F4)) {
                Sleep(1400);
                BOOL back = FALSE;
                desktops->IsWindowOnCurrentVirtualDesktop(original, &back);
                std::cout << (back ? "PASS" : "FAIL") << " returned to initial desktop" << std::endl;
                if (!back)
                    result = 1;
            } else
                result = 1;
        } else {
            puts("Cannot verify test desktop, skipping removal.");
            result = 1;
        }
        DestroyWindow(original);
    }
    desktops.Reset();
    CoUninitialize();
    if (probe)
        DestroyWindow(probe);
    SetCursorPos(origin.x, origin.y);
    return result;
}
