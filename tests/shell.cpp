#include "shell/integration.h"
#include "settings/dialogs.h"
#include <cstdio>
using namespace integration;
static int count = 0;
static void CALLBACK chooseApp(HWND, UINT, UINT_PTR id, DWORD) {
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND dialog, LPARAM) -> BOOL {
            HWND list = GetDlgItem(dialog, 50);
            if (!list)
                return TRUE;
            count = int(SendMessageW(list, LB_GETCOUNT, 0, 0));
            if (!count &&
                reinterpret_cast<settings::Dialog*>(GetWindowLongPtrW(dialog, DWLP_USER))->catalog.task)
                return FALSE;
            if (count)
                SendMessageW(list, LB_SETSEL, TRUE, 0);
            PostMessageW(dialog, WM_COMMAND, count > 0 ? IDOK : IDCANCEL, 0);
            return FALSE;
        },
        0);
    if (count)
        KillTimer(nullptr, id);
}
static int run() {
    Config cfg;
    settings::Dialog d{cfg};
    auto timer = SetTimer(nullptr, 0, 700, chooseApp);
    bool chosen = d.open(nullptr, 103);
    KillTimer(nullptr, timer);
    printf("AppsFolder items %d, selected %d\n", count, chosen);
    if (!chosen || d.selectedPins.empty() || !d.selectedPins.front().path.starts_with(apps))
        return 1;
    Loader loader;
    loader.start(nullptr);
    loader.request({d.selectedPins.front(), Pin{bin}});
    vector<Icon> icons;
    for (int i = 0; i < 70 && !loader.take(icons); i++)
        Sleep(100);
    if (icons.size() != 2 || !icons[0]->image || !icons[1]->image)
        return 2;
    puts("PASS shell app and recycle bin icon handles");
    auto filename = (folder() / L"ShellTest.exe").wstring();
    ComPtr<IShellItem> item;
    ComPtr<IDataObject> data;
    check(SHCreateItemFromParsingName(filename.c_str(), nullptr, IID_PPV_ARGS(&item)));
    check(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data)));
    DropTarget receiver;
    vector<wstring> result;
    receiver.hover = [](POINT, bool) { return false; };
    receiver.add = [&](vector<wstring> paths, bool) { result = std::move(paths); };
    DWORD action = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    check(receiver.DragEnter(data.Get(), 0, {0, 0}, &action));
    if (action != DROPEFFECT_COPY)
        return 3;
    check(receiver.Drop(data.Get(), 0, {0, 0}, &action));
    if (action != DROPEFFECT_NONE || result.size() != 1 || _wcsicmp(filename.c_str(), result[0].c_str()))
        return 4;
    puts("PASS Shell IDataObject file drop and no source deletion request");
    return 0;
}
int wmain() {
    OleInitialize(nullptr);
    int rc = 5;
    try {
        rc = run();
    } catch (HRESULT e) {
        printf("HRESULT %lx\n", e);
    }
    OleUninitialize();
    return rc;
}
