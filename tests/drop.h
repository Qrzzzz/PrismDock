#pragma once
// External OLE source. Never offers a move action for anything but a test-owned scratch file.
class ProbeSource final : public IDropSource {
    HWND receiver;
    ULONGLONG start = GetTickCount64();

  public:
    explicit ProbeSource(HWND h) : receiver(h) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != IID_IUnknown && id != IID_IDropSource) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL cancel, DWORD keys) override {
        POINT here{};
        GetCursorPos(&here);
        auto age = GetTickCount64() - start;
        if (cancel || age > 2400)
            return DRAGDROP_S_CANCEL;
        if (keys & MK_LBUTTON)
            return S_OK;
        return WindowFromPoint(here) == receiver ? DRAGDROP_S_DROP : DRAGDROP_S_CANCEL;
    }
};
static bool shellDrop(HWND surface, POINT where, const fs::path& file, int answer = 0) {
    ComPtr<IShellItem> item;
    ComPtr<IDataObject> data;
    if (FAILED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        FAILED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data))))
        return false;
    SetCursorPos(where.x, where.y);
    Sleep(450);
    if (WindowFromPoint(where) != surface) {
        puts("missing drop target");
        return false;
    }
    auto box = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"BUTTON", L"Prism test file",
                               WS_POPUP | WS_VISIBLE | BS_PUSHBUTTON, where.x - 90, where.y - 300, 180, 48,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    POINT from{where.x, where.y - 280};
    SetCursorPos(from.x, from.y);
    Sleep(130);
    if (!box || WindowFromPoint(from) != box) {
        puts("missing source window");
        if (box)
            DestroyWindow(box);
        return false;
    }
    INPUT press{};
    press.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    if (SendInput(1, &press, sizeof press) != 1) {
        DestroyWindow(box);
        return false;
    }
    Sleep(85);
    MSG msg;
    while (PeekMessageW(&msg, box, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE)) {
    }
    ProbeSource source(surface);
    DWORD result = 0, pid = 0;
    GetWindowThreadProcessId(surface, &pid);
    std::atomic<bool> done = false, answered = false;
    std::thread timer([&] {
        for (int i = 0; i < 90 && !done; i++) {
            Sleep(50);
            if (i < 10)
                SetCursorPos(where.x, where.y - 28 * (9 - i));
            if (i == 13) {
                INPUT release{};
                release.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                SendInput(1, &release, sizeof release);
            }
            if (i == 65)
                PostMessageW(box, WM_CANCELMODE, 0, 0);
            if (answer && !answered) {
                auto dialog = FindWindowW(L"#32770", L"Prism Dock");
                DWORD other = 0;
                GetWindowThreadProcessId(dialog, &other);
                if (dialog && other == pid && GetDlgItem(dialog, IDOK) && GetDlgItem(dialog, IDCANCEL)) {
                    auto label = FindWindowExW(dialog, nullptr, L"Static", L"将 1 个项目移至回收站？");
                    if (label) {
                        PostMessageW(dialog, WM_COMMAND, answer, 0);
                        answered = true;
                    }
                }
            }
        }
    });
    auto hr = DoDragDrop(data.Get(), &source, DROPEFFECT_COPY | DROPEFFECT_MOVE, &result);
    done = true;
    timer.join();
    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) {
        press.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &press, sizeof press);
    }
    DestroyWindow(box);
    Sleep(1100);
    printf("OLE result %lx, effect %lu, answer %d\n", hr, result, int(answered));
    return hr == DRAGDROP_S_DROP && result == DROPEFFECT_NONE && (!answer || answered);
}
