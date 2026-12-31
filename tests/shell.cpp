#include "shell/integration.h"
#include "dock/status.h"
#include "settings/dialogs.h"
#include <cstdio>
#include <wincodec.h>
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
static bool shortcuts() {
    auto dir = fs::temp_directory_path() / (L"PrismLinks-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                            std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dir))
        return false;
    auto url = dir / L"网页.url", lnk = dir / L"入口.lnk";
    std::ofstream(url, std::ios::binary)
        << "\xef\xbb\xbf[InternetShortcut]\r\nURL=https://Example.org/中文?ID=Ab#X\r\n";
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> save;
    check(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)));
    check(link->SetPath(url.c_str()));
    check(link.As(&save));
    check(save->Save(lnk.c_str(), TRUE));
    Pin p{lnk.wstring()};
    Config cfg;
    cfg.file = dir / L"pins.ini";
    if (!resolveShortcut(p))
        return false;
    cfg.pins = {p};
    if (!cfg.save())
        return false;
    auto executable = folder() / L"ShellTest.exe";
    auto executableLink = dir / L"程序.lnk";
    check(link->SetPath(executable.c_str()));
    check(save->Save(executableLink.c_str(), TRUE));
    auto programActions = fileActions({executable.wstring()});
    auto shortcutActions = fileActions({executableLink.wstring()});
    auto folderActions = fileActions({dir.wstring()});
    auto webActions = fileActions({p.path});
    fs::remove(executableLink);
    fs::remove(lnk);
    fs::remove(url);
    cfg.load();
    fs::remove(cfg.file);
    fs::remove(dir);
    return programActions.administrator && samePath(programActions.location.native(), executable.native()) &&
           shortcutActions.administrator && samePath(shortcutActions.location.native(), executable.native()) &&
           !folderActions.administrator && samePath(folderActions.location.native(), dir.native()) &&
           !webActions.administrator && webActions.location.empty() &&
           cfg.pins == vector<Pin>{p} && p.name == L"入口" && p.path == L"https://Example.org/中文?ID=Ab#X" &&
           pinKey(p) == pinKey({L"https://example.org/中文?ID=Ab#X"}) &&
           pinKey(p) != pinKey({L"https://example.org/中文?ID=ab#X"}) && load(p)->image;
}
static bool pngIcon() {
    // A 2×1 PNG with one semi-transparent red pixel and one transparent pixel.
    static constexpr BYTE png[] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0xf4, 0x22, 0x7f, 0x8a, 0x00, 0x00, 0x00,
        0x0f, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xd0,
        0xc0, 0x00, 0x04, 0x00, 0x0a, 0x81, 0x01, 0x80, 0x0d, 0x80, 0xfe, 0xe7,
        0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
    auto path = fs::temp_directory_path() /
                (L"PrismIcon-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                 std::to_wstring(GetTickCount64()) + L".png");
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(png), sizeof png);
    auto icon = load({L"https://example.org", L"", path.wstring()});
    fs::remove(path);
    ComPtr<IWICImagingFactory> imaging;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> converted;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging)));
    check(imaging->CreateBitmapFromHICON(icon->image, &bitmap));
    check(imaging->CreateFormatConverter(&converted));
    check(converted->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                nullptr, 0, WICBitmapPaletteTypeCustom));
    UINT w = 0, h = 0;
    check(converted->GetSize(&w, &h));
    if (w != 2 || h != 2)
        return false;
    std::array<BYTE, 16> pixels{};
    check(converted->CopyPixels(nullptr, 8, UINT(pixels.size()), pixels.data()));
    return pixels == std::array<BYTE, 16>{0, 0, 128, 128};
}
static int run() {
    if (status::unread(L"(12) 收件箱") != 12 || status::unread(L"[99+] 消息") != 100 ||
        status::unread(L"[2026] 项目") || status::progress(L"正在下载 48%") != 48 ||
        status::progress(L"已完成 100%") != -1 || status::progress(L"缩放 90%") != -1)
        return 7;
    puts("PASS title counters and task percentages");
    if (!shortcuts())
        return 6;
    puts("PASS shortcut migration and file menu action eligibility");
    if (!pngIcon())
        return 9;
    puts("PASS custom PNG preserves alpha in the renderer's WIC icon upload");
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
    ComPtr<IDataObject> browser;
    check(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&browser)));
    FORMATETC format{CLIPFORMAT(RegisterClipboardFormatW(L"UniformResourceLocatorW")), nullptr,
                     DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    constexpr wchar_t url[] = L"https://example.org/Docs?topic=Dock#Home";
    STGMEDIUM medium{TYMED_HGLOBAL};
    medium.hGlobal = GlobalAlloc(GMEM_MOVEABLE, sizeof url);
    memcpy(GlobalLock(medium.hGlobal), url, sizeof url);
    GlobalUnlock(medium.hGlobal);
    check(browser->SetData(&format, &medium, TRUE));
    action = DROPEFFECT_LINK;
    check(receiver.DragEnter(browser.Get(), 0, {0, 0}, &action));
    if (action != DROPEFFECT_LINK)
        return 7;
    check(receiver.Drop(browser.Get(), 0, {0, 0}, &action));
    if (result != vector<wstring>{url} || action != DROPEFFECT_NONE)
        return 8;
    puts("PASS browser URL link drop");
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
