#include "integration.h"
#include <propsys.h>
#include <propkey.h>
#include <commoncontrols.h>
namespace integration {
static wstring appid(IPropertyStore* store) {
    PROPVARIANT v{};
    wstring id;
    if (store && SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &v)) && v.vt == VT_LPWSTR && v.pwszVal)
        id = v.pwszVal;
    PropVariantClear(&v);
    return id;
}
wstring title(const Pin& p) {
    if (!p.name.empty())
        return p.name;
    if (p.path == bin)
        return L"回收站";
    auto name = fs::path(p.path).stem().wstring();
    return name.empty() ? p.path : name;
}
static Icon load(const Pin& p) {
    auto a = std::make_shared<Asset>();
    a->target = p.path;
    if (p.path.starts_with(apps)) {
        a->id = p.path.substr(apps.size());
        ComPtr<IShellItem2> item;
        if (SUCCEEDED(SHCreateItemFromParsingName(p.path.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            PWSTR target = nullptr;
            if (SUCCEEDED(item->GetString(PKEY_Link_TargetParsingPath, &target)) && target) {
                wchar_t path[32768]{};
                DWORD len = ExpandEnvironmentStringsW(target, path, 32768);
                if (len && len <= 32768 && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
                    a->target = path;
                CoTaskMemFree(target);
            }
        }
    }
    if (!_wcsicmp(fs::path(p.path).extension().c_str(), L".lnk")) {
        ComPtr<IShellLinkW> l;
        ComPtr<IPersistFile> file;
        ComPtr<IPropertyStore> store;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l))) &&
            SUCCEEDED(l.As(&file)) && SUCCEEDED(file->Load(p.path.c_str(), STGM_READ))) {
            wchar_t path[32768]{};
            l->GetPath(path, 32768, nullptr, 0);
            if (*path)
                a->target = path;
            if (SUCCEEDED(l.As(&store)))
                a->id = appid(store.Get());
        }
    }
    if (p.path == bin && p.icon.empty()) {
        wchar_t dll[MAX_PATH];
        GetSystemDirectoryW(dll, MAX_PATH);
        wstring path = wstring(dll) + L"\\shell32.dll";
        SHDefExtractIconW(path.c_str(), binFull() ? 32 : 31, 0, &a->image, nullptr, MAKELONG(96, 32));
    }
    auto path = p.icon.empty() ? p.path : p.icon;
    // Prefer the embedded, high-resolution application icon without opening Shell image lists.
    if (!a->image && !_wcsicmp(fs::path(path).extension().c_str(),L".exe"))
        SHDefExtractIconW(path.c_str(),0,0,&a->image,nullptr,MAKELONG(96,32));
    if (!a->image && !_wcsicmp(fs::path(path).extension().c_str(), L".ico"))
        a->image = (HICON)LoadImageW(nullptr, path.c_str(), IMAGE_ICON, 96, 96, LR_LOADFROMFILE);
    if (!a->image) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr);
        SHFILEINFOW info{};
        if (SHGetFileInfoW(pidl ? (LPCWSTR)pidl : path.c_str(), 0, &info, sizeof info,
                           SHGFI_SYSICONINDEX | SHGFI_ICON | SHGFI_LARGEICON | (pidl ? SHGFI_PIDL : 0))) {
            ComPtr<IImageList> list;
            if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_PPV_ARGS(&list))))
                list->GetIcon(info.iIcon, ILD_TRANSPARENT, &a->image);
            if (!a->image)
                a->image = info.hIcon;
            else if (info.hIcon)
                DestroyIcon(info.hIcon);
        }
        CoTaskMemFree(pidl);
    }
    if (!a->image)
        a->image = CopyIcon(LoadIconW(nullptr, IDI_APPLICATION));
    return a;
}
void Loader::start(HWND h) {
    notify = h;
    thread = std::thread([this] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::unique_lock guard(lock);
        for (;;) {
            cv.wait(guard, [this] { return quitting || generation != done; });
            if (quitting)
                break;
            auto pins = pending;
            int g = generation;
            guard.unlock();
            vector<Icon> icons;
            for (auto& pin : pins)
                icons.push_back(load(pin));
            guard.lock();
            if (g == generation) {
                result = std::move(icons);
                done = g;
                PostMessageW(notify, ICONS, 0, 0);
            }
        }
        guard.unlock();
        CoUninitialize();
    });
}
void Loader::request(const vector<Pin>& pins) {
    std::lock_guard guard(lock);
    pending = pins;
    ++generation;
    cv.notify_one();
}
bool Loader::take(vector<Icon>& target) {
    std::lock_guard guard(lock);
    if (result.empty() || done != generation)
        return false;
    target = std::move(result);
    return true;
}
Loader::~Loader() {
    {
        std::lock_guard guard(lock);
        quitting = true;
    }
    cv.notify_one();
    if (thread.joinable())
        thread.join();
}
vector<Window> windows(bool needIds) {
    struct Scan{bool ids;vector<Window> result;} scan{needIds};
    EnumWindows(
        [](HWND h, LPARAM data) -> BOOL {
            if (!IsWindowVisible(h) || own(h) || !GetWindowTextLengthW(h) ||
                (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || GetWindow(h, GW_OWNER))
                return TRUE;
            DWORD cloak = 0;
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak);
            if (cloak)
                return TRUE;
            DWORD pid;
            GetWindowThreadProcessId(h, &pid);
            auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process)
                return TRUE;
            wchar_t exe[32768]{}, id[1024]{};
            DWORD len = 32768;
            QueryFullProcessImageNameW(process, 0, exe, &len);
            len = 1024;
            static auto getId = reinterpret_cast<LONG(WINAPI*)(HANDLE, DWORD*, PWSTR)>(
                GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetApplicationUserModelId"));
            if (!getId || getId(process, &len, id) != ERROR_SUCCESS)
                id[0] = 0;
            CloseHandle(process);
            auto& scan=*reinterpret_cast<Scan*>(data);
            Window v{h, exe, id};
            auto c = cls(h);
            if (c == L"ApplicationFrameWindow" || (scan.ids&&v.id.empty())) {
                ComPtr<IPropertyStore> store;
                if (SUCCEEDED(SHGetPropertyStoreForWindow(h, IID_PPV_ARGS(&store))))
                    v.id = appid(store.Get());
            }
            if (c != L"Progman" && c != L"WorkerW")
                scan.result.push_back(std::move(v));
            return TRUE;
        },
        LPARAM(&scan));
    return std::move(scan.result);
}
bool matches(const Window& v, const Pin& p, const Icon& a) {
    if (a && !a->id.empty() && !v.id.empty()) {
        if (!_wcsicmp(v.id.c_str(), a->id.c_str()))
            return true;
        if (a->id.find(L'!') != wstring::npos)
            return false;
    }
    auto& target = a ? a->target : p.path;
    if (p.path == L"ms-settings:")
        return (cls(v.h) == L"ApplicationFrameWindow" &&
                v.id.find(L"immersivecontrolpanel") != wstring::npos) ||
               v.exe.ends_with(L"SystemSettings.exe");
    if (_wcsicmp(v.exe.c_str(), target.c_str()) == 0) {
        if (!_wcsicmp(fs::path(v.exe).filename().c_str(), L"explorer.exe"))
            return cls(v.h) == L"CabinetWClass";
        return true;
    }
    if (!_wcsicmp(fs::path(target).filename().c_str(), L"notepad.exe") &&
        v.id.find(L"WindowsNotepad") != wstring::npos)
        return true;
    return false;
}
void activate(HWND h) {
    if (IsIconic(h))
        ShowWindowAsync(h, SW_RESTORE);
    SetForegroundWindow(h);
}
void launch(HWND owner, const wstring& path) {
    SHELLEXECUTEINFOW s{sizeof s};
    s.hwnd = owner;
    s.lpFile = path.c_str();
    s.nShow = SW_SHOWNORMAL;
    if (path.starts_with(apps)) {
        ComPtr<IApplicationActivationManager> a;
        DWORD pid = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER,
                                       IID_PPV_ARGS(&a))) &&
            SUCCEEDED(a->ActivateApplication(path.substr(apps.size()).c_str(), nullptr, AO_NONE, &pid)))
            return;
    }
    ShellExecuteExW(&s);
}
bool binFull() {
    SHQUERYRBINFO b{sizeof b};
    return SUCCEEDED(SHQueryRecycleBinW(nullptr, &b)) && b.i64NumItems > 0;
}
void recycle(HWND h, const vector<wstring>& paths) {
    if (MessageBoxW(h, (L"将 " + std::to_wstring(paths.size()) + L" 个项目移至回收站？").c_str(),
                    L"Prism Dock", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK)
        return;
    ComPtr<IFileOperation> op;
    try {
        check(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&op)));
        check(op->SetOwnerWindow(h));
        check(op->SetOperationFlags(FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO | FOF_WANTNUKEWARNING));
        for (auto& path : paths) {
            wchar_t root[MAX_PATH]{};
            if (!GetVolumePathNameW(path.c_str(), root, MAX_PATH) || GetDriveTypeW(root) != DRIVE_FIXED)
                throw HRESULT(E_ACCESSDENIED);
            ComPtr<IShellItem> item;
            check(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)));
            check(op->DeleteItem(item.Get(), nullptr));
        }
        check(op->PerformOperations());
    } catch (HRESULT) {
        MessageBoxW(h, L"无法移至回收站。仅支持本地固定磁盘。", L"Prism Dock", MB_ICONWARNING);
    }
}
static FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
HRESULT DropTarget::DragEnter(IDataObject* o, DWORD k, POINTL p, DWORD* effect) {
    accepted = o->QueryGetData(&format) == S_OK;
    return DragOver(k, p, effect);
}
HRESULT DropTarget::DragOver(DWORD, POINTL p, DWORD* effect) {
    bool bin = hover({p.x, p.y}, accepted);
    *effect = accepted ? (*effect & (bin ? DROPEFFECT_MOVE : DROPEFFECT_COPY)) : DROPEFFECT_NONE;
    return S_OK;
}
HRESULT DropTarget::DragLeave() {
    hover({}, false);
    accepted = false;
    return S_OK;
}
HRESULT DropTarget::Drop(IDataObject* o, DWORD k, POINTL p, DWORD* effect) {
    DragOver(k, p, effect);
    STGMEDIUM medium{};
    vector<wstring> paths;
    if (*effect && SUCCEEDED(o->GetData(&format, &medium))) {
        auto hd = (HDROP)medium.hGlobal;
        UINT count = DragQueryFileW(hd, 0xffffffff, nullptr, 0);
        for (UINT i = 0; i < count; i++) {
            wchar_t path[32768]{};
            if (DragQueryFileW(hd, i, path, 32768))
                paths.emplace_back(path);
        }
        ReleaseStgMedium(&medium);
    }
    // Use the target advertised by the final DragOver, before magnification is reset.
    const bool recycleTarget = *effect == DROPEFFECT_MOVE;
    DragLeave();
    // The shell operation handles recycling. Never ask the source to delete files.
    *effect = DROPEFFECT_NONE;
    if (!paths.empty())
        add(std::move(paths), recycleTarget);
    return S_OK;
}
} // namespace integration
