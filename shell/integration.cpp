#include "integration.h"
#include "icon_batch.h"
#include "tray.h"
#include <propsys.h>
#include <propkey.h>
#include <commoncontrols.h>
#include <exdisp.h>
#include <shlwapi.h>
namespace integration {
// AppsFolder also returns absolute file-system names. Keep native paths in UTF-16.
wstring fileTarget(const wstring& value) {
    if (value.starts_with(apps)) {
        auto key = value.substr(apps.size());
        if (fs::path(key).is_absolute())
            return key;
    }
    return value;
}
static int client(const wstring& path) {
    auto name = PathFindFileNameW(path.c_str());
    if (!_wcsicmp(name, L"QQ.exe") || !_wcsicmp(name, L"QQ") || !_wcsicmp(name, L"Tencent.QQ"))
        return 1;
    if (!_wcsicmp(name, L"Weixin.exe") || !_wcsicmp(name, L"WeChat.exe") || !wcscmp(name, L"微信") ||
        !_wcsicmp(name, L"WeChat"))
        return 2;
    return 0;
}
bool clientMatch(const wstring& path, const wstring& exe) {
    int app = client(path);
    return app && app == client(exe);
}
wstring explorerPath(HWND h) {
    if (cls(h) != L"CabinetWClass")
        return {};
    ComPtr<IShellWindows> list;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&list))))
        return {};
    long count = 0;
    list->get_Count(&count);
    for (long i = 0; i < count; i++) {
        VARIANT key{};
        key.vt = VT_I4;
        key.lVal = i;
        ComPtr<IDispatch> item;
        ComPtr<IWebBrowser2> browser;
        SHANDLE_PTR handle = 0;
        if (FAILED(list->Item(key, &item)) || !item || FAILED(item.As(&browser)) ||
            FAILED(browser->get_HWND(&handle)) || HWND(handle) != h)
            continue;
        BSTR url = nullptr;
        if (SUCCEEDED(browser->get_LocationURL(&url)) && url) {
            wchar_t path[32768]{};
            DWORD n = 32768;
            auto hr = PathCreateFromUrlW(url, path, &n, 0);
            SysFreeString(url);
            if (SUCCEEDED(hr))
                return path;
        }
    }
    return {};
}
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
    fs::path path(fileTarget(p.path));
    auto attr = GetFileAttributesW(path.c_str());
    auto name = attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)
                    ? path.filename().wstring()
                    : path.stem().wstring();
    return name.empty() ? p.path : name;
}
Icon load(const Pin& p, int binState) {
    auto a = std::make_shared<Asset>();
    a->path = p.path;
    a->target = fileTarget(p.path);
    if (a->target.starts_with(apps)) {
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
    if (p.path == bin && p.icon.empty() && binState >= 0) {
        wchar_t dll[MAX_PATH];
        GetSystemDirectoryW(dll, MAX_PATH);
        wstring path = wstring(dll) + L"\\shell32.dll";
        SHDefExtractIconW(path.c_str(), binState ? 32 : 31, 0, &a->image, nullptr, MAKELONG(96, 32));
    }
    auto path = p.icon.empty() ? fileTarget(p.path) : p.icon;
    // Prefer the embedded, high-resolution application icon without opening Shell image lists.
    if (!a->image && !_wcsicmp(fs::path(path).extension().c_str(), L".exe"))
        SHDefExtractIconW(path.c_str(), 0, 0, &a->image, nullptr, MAKELONG(96, 32));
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
        vector<Icon> previous;
        vector<Pin> sources;
        std::unique_lock guard(lock);
        for (;;) {
            cv.wait(guard, [this] {
                return quitting || generation != done || !dragPath.empty() || (checkBin && !pending.empty());
            });
            if (quitting)
                break;
            if (!dragPath.empty()) {
                auto path = std::exchange(dragPath, {});
                guard.unlock();
                auto icon = load(Pin{path});
                guard.lock();
                dragResult = std::move(icon);
                PostMessageW(notify, ICONS, 1, 0);
                continue;
            }
            // Publish the Shell icons first. A full recycle-bin query can take seconds.
            if (checkBin && generation == done) {
                checkBin = false;
                if (std::none_of(pending.begin(), pending.end(), [](auto& p) { return p.path == bin; }))
                    continue;
                guard.unlock();
                int full = binFull();
                guard.lock();
                if (binState.exchange(full) != full) {
                    for (auto& source : sources)
                        if (source.path == bin)
                            source.path.clear();
                    ++generation;
                }
                continue;
            }
            auto pins = pending;
            int g = generation;
            guard.unlock();
            vector<Icon> icons;
            {
                IconBatch batch;
                for (auto& pin : pins) {
                    auto it = std::find_if(sources.begin(), sources.end(), [&](auto& old) {
                        return old.path == pin.path && old.icon == pin.icon;
                    });
                    Icon icon;
                    if (it != sources.end())
                        icon = previous[it - sources.begin()];
                    else if (notify && pin.path.starts_with(apps) && fileTarget(pin.path).starts_with(apps))
                        icon = batch.resolve(pin);
                    icons.push_back(icon ? std::move(icon) : load(pin, binState.load()));
                }
            }
            previous = icons;
            sources = std::move(pins);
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
void Loader::refreshBin() {
    std::lock_guard guard(lock);
    checkBin = true;
    cv.notify_one();
}
void Loader::requestDrag(wstring path) {
    std::lock_guard guard(lock);
    dragPath = std::move(path);
    cv.notify_one();
}
Icon Loader::takeDrag() {
    std::lock_guard guard(lock);
    return std::move(dragResult);
}
void Loader::request(const vector<Pin>& pins) {
    std::lock_guard guard(lock);
    if (std::none_of(pending.begin(), pending.end(), [](auto& p) { return p.path == bin; }))
        checkBin = true;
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
    struct Scan {
        bool ids;
        vector<Window> result;
    } scan{needIds};
    EnumWindows(
        [](HWND h, LPARAM data) -> BOOL {
            bool tray = !IsWindowVisible(h);
            if (own(h) || !GetWindowTextLengthW(h) ||
                (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || GetWindow(h, GW_OWNER))
                return TRUE;
            if (tray) {
                auto type = cls(h);
                if (type != L"Chrome_WidgetWin_1" && type != L"WeChatMainWndForPC" &&
                    !(type.starts_with(L"Qt") && type.ends_with(L"QWindowIcon")))
                    return TRUE;
                auto r = bounds(h);
                if (r.right - r.left < 360 || r.bottom - r.top < 300)
                    return TRUE;
            }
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
            auto& scan = *reinterpret_cast<Scan*>(data);
            if (tray) {
                int app = client(exe);
                if (!app)
                    return TRUE;
                wchar_t name[96]{};
                GetWindowTextW(h, name, 96);
                wstring caption(name);
                if (app == 1 && caption != L"QQ")
                    return TRUE;
                if (app == 2 && caption != L"微信" && caption != L"WeChat" && caption != L"Weixin")
                    return TRUE;
            }
            Window v{h, exe, id, tray};
            auto c = cls(h);
            if (c == L"ApplicationFrameWindow" || (scan.ids && v.id.empty())) {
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
    if (clientMatch(p.path, v.exe) || (a && clientMatch(a->target, v.exe)))
        return true;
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
        if (!_wcsicmp(PathFindFileNameW(v.exe.c_str()), L"explorer.exe"))
            return cls(v.h) == L"CabinetWClass";
        return true;
    }
    if (!_wcsicmp(PathFindFileNameW(target.c_str()), L"notepad.exe") &&
        v.id.find(L"WindowsNotepad") != wstring::npos)
        return true;
    return false;
}
void activate(HWND h) {
    if (!IsWindowVisible(h) || IsIconic(h)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        auto proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        wchar_t path[32768]{};
        DWORD length = 32768;
        if (proc) {
            QueryFullProcessImageNameW(proc, 0, path, &length);
            CloseHandle(proc);
        }
        if (int app = client(path)) {
            static std::atomic<bool> restoring{};
            static std::jthread worker;
            if (restoring.exchange(true))
                return;
            AllowSetForegroundWindow(pid);
            worker = std::jthread([app, h, pid] {
                bool direct = app == 1 && invokeQQ(pid);
                bool ok = direct;
                if (!ok && SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
                    ok = invokeTray(app == 1);
                    CoUninitialize();
                }
                // The tray may restore a different top-level HWND or disappear before Invoke returns.
                bool found = false;
                for (int attempt = 0; attempt < (ok ? 10 : 2) && !found; attempt++) {
                    Sleep(60);
                    for (auto& w : windows(false)) {
                        DWORD owner = 0;
                        GetWindowThreadProcessId(w.h, &owner);
                        if (owner != pid || w.tray || !IsWindowEnabled(w.h))
                            continue;
                        if (IsIconic(w.h)) {
                            if (!ok && h == w.h)
                                ShowWindowAsync(h, SW_RESTORE);
                            else
                                continue;
                        }
                        if (w.h != h && GetForegroundWindow() != w.h) {
                            wchar_t title[32]{};
                            GetWindowTextW(w.h, title, 32);
                            if (wstring(title) != L"QQ" && wstring(title) != L"微信" &&
                                wstring(title) != L"WeChat" && wstring(title) != L"Weixin")
                                continue;
                        }
                        SetForegroundWindow(w.h);
                        found = true;
                        break;
                    }
                }
                if (!found && direct && SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
                    ok = invokeTray(true);
                    CoUninitialize();
                }
                if (!found && !ok)
                    logEvent(L"client tray unavailable");
                restoring = false;
            });
            return;
        }
        if (!IsWindowVisible(h))
            return;
        ShowWindowAsync(h, SW_RESTORE);
    }
    auto popup = GetLastActivePopup(h);
    SetForegroundWindow(IsWindowVisible(popup) && !IsWindowEnabled(h) ? popup : h);
}
void launch(HWND owner, const wstring& original) {
    auto path = fileTarget(original);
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
    if (fs::path(path).is_absolute()) {
        PIDLIST_ABSOLUTE target = nullptr;
        if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &target, 0, nullptr))) {
            s.fMask = SEE_MASK_IDLIST;
            s.lpIDList = target;
            s.lpFile = nullptr;
            ShellExecuteExW(&s);
            CoTaskMemFree(target);
            return;
        }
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
    accepted = (!allow || allow()) && o->QueryGetData(&format) == S_OK;
    STGMEDIUM medium{};
    if (accepted && preview && SUCCEEDED(o->GetData(&format, &medium))) {
        wchar_t path[32768]{};
        if (DragQueryFileW((HDROP)medium.hGlobal, 0, path, 32768))
            preview(path);
        ReleaseStgMedium(&medium);
    }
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
