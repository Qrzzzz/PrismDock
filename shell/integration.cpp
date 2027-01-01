#include "integration.h"
#include "steam.h"
#include "icon_batch.h"
#include "tray.h"
#include <propsys.h>
#include <propkey.h>
#include <commoncontrols.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <wincodec.h>
namespace integration {
bool ensureBin(vector<Pin>& pins) {
    if (std::any_of(pins.begin(), pins.end(), [](auto& p) { return p.path == bin; }))
        return true;
    if (pins.size() >= 256)
        return false;
    pins.push_back({bin, i18n::tr(L"回收站")});
    return true;
}
static constexpr auto desktopKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel";
static constexpr auto binId = L"{645FF040-5081-101B-9F08-00AA002F954E}";
bool desktopBinHidden() {
    DWORD value{}, size = sizeof value;
    return RegGetValueW(HKEY_CURRENT_USER, desktopKey, binId, RRF_RT_REG_DWORD, nullptr, &value, &size) ==
               ERROR_SUCCESS &&
           value;
}

struct DesktopLayout {
    ComPtr<IShellView> view;
    ComPtr<IFolderView> folder;
    vector<PCUITEMID_CHILD> items;
    vector<POINT> positions;
    ~DesktopLayout() {
        for (auto item : items)
            ILFree(const_cast<PITEMID_CHILD>(item));
    }
    bool capture() {
        ComPtr<IShellWindows> windows;
        ComPtr<IDispatch> desktop;
        ComPtr<IServiceProvider> services;
        ComPtr<IShellBrowser> browser;
        VARIANT where{}, empty{};
        where.vt = VT_I4;
        where.lVal = CSIDL_DESKTOP;
        long hwnd{};
        if (FAILED(
                CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))) ||
            FAILED(windows->FindWindowSW(&where, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &desktop)) ||
            !desktop || FAILED(desktop.As(&services)) ||
            FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
            FAILED(browser->QueryActiveShellView(&view)) || FAILED(view.As(&folder)))
            return false;
        if (folder->GetAutoArrange() == S_OK)
            return true;
        ComPtr<IEnumIDList> entries;
        if (FAILED(folder->Items(SVGIO_ALLVIEW, IID_PPV_ARGS(&entries))) || !entries)
            return false;
        PITEMID_CHILD item{};
        while (entries->Next(1, &item, nullptr) == S_OK) {
            POINT pos{};
            if (FAILED(folder->GetItemPosition(item, &pos))) {
                ILFree(item);
                return false;
            }
            items.push_back(item);
            positions.push_back(pos);
        }
        return true;
    }
    void restore() {
        vector<PCUITEMID_CHILD> moved;
        vector<POINT> points;
        for (size_t i = 0; i < items.size(); ++i) {
            POINT now{};
            if (folder->GetItemPosition(items[i], &now) == S_OK &&
                (now.x != positions[i].x || now.y != positions[i].y)) {
                moved.push_back(items[i]);
                points.push_back(positions[i]);
            }
        }
        if (!moved.empty())
            folder->SelectAndPositionItems(UINT(moved.size()), moved.data(), points.data(),
                                           SVSI_POSITIONITEM);
    }
};
bool setDesktopBinHidden(bool hidden) {
    DesktopLayout layout;
    if (!layout.capture())
        return false;
    auto write = [](DWORD value) {
        return RegSetKeyValueW(HKEY_CURRENT_USER, desktopKey, binId, REG_DWORD, &value, sizeof value) ==
               ERROR_SUCCESS;
    };
    if (!write(hidden))
        return false;
    // Refresh only the desktop view. Keep Explorer's auto-arrange policy intact.
    if (FAILED(layout.view->Refresh())) {
        write(!hidden);
        return false;
    }
    layout.restore();
    return true;
}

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
static std::wstring_view cleanPath(std::wstring_view path) {
    while (path.size() > 3 && path.back() == L'\\')
        path.remove_suffix(1);
    return path;
}
PinKey pinKey(const Pin& pin) {
    auto path = fileTarget(pin.path);
    if (isWeb(path)) {
        // HTTP paths, query values and fragments can all be case sensitive.
        auto split = path.find(L"://");
        auto end = split == wstring::npos ? 0 : path.find_first_of(L"/?#", split + 3);
        CharLowerBuffW(path.data(), DWORD(std::min(end, path.size())));
        if (end == wstring::npos)
            path += L"/";
    } else {
        path.resize(cleanPath(path).size());
        CharLowerBuffW(path.data(), DWORD(path.size()));
    }
    return {std::move(path), pin.arguments};
}
bool samePath(std::wstring_view a, std::wstring_view b) {
    a = cleanPath(a);
    b = cleanPath(b);
    return a.size() == b.size() && !_wcsnicmp(a.data(), b.data(), a.size());
}

// ShellWindows may expose multiple tabs under one top-level Explorer HWND.
static void resolveFolders(vector<Window>& windows) {
    vector<Window*> folders;
    for (auto& w : windows)
        if (cls(w.h) == L"CabinetWClass")
            folders.push_back(&w);
    if (folders.empty())
        return;
    ComPtr<IShellWindows> list;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&list))))
        return;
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
            FAILED(browser->get_HWND(&handle)))
            continue;
        auto it = std::find_if(folders.begin(), folders.end(), [&](auto w) { return w->h == HWND(handle); });
        if (it == folders.end())
            continue;
        ComPtr<IServiceProvider> services;
        ComPtr<IShellBrowser> shell;
        HWND tab{};
        if (SUCCEEDED(browser.As(&services)) &&
            SUCCEEDED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&shell))) &&
            SUCCEEDED(shell->GetWindow(&tab)) && tab && !IsWindowVisible(tab))
            continue;
        auto& w = **it;
        BSTR url = nullptr;
        if (SUCCEEDED(browser->get_LocationURL(&url)) && url) {
            wchar_t path[32768]{};
            DWORD n = 32768;
            if (SUCCEEDED(PathCreateFromUrlW(url, path, &n, 0)))
                w.folder = path;
            SysFreeString(url);
        }
        if (w.folder.empty()) {
            BSTR name = nullptr;
            if (SUCCEEDED(browser->get_LocationName(&name)) && name) {
                w.location = name;
                SysFreeString(name);
            }
        }
    }
}

static Caption folderCaption(fs::path path) {
    if (!path.has_filename())
        path = path.parent_path();
    if (path == path.root_path())
        return {path.wstring(), {}};
    return {path.filename().wstring(), path.parent_path().wstring()};
}

Caption windowCaption(const Window& window) {
    if (!window.folder.empty())
        return folderCaption(window.folder);
    if (!window.location.empty())
        return {window.location, {}};
    wchar_t text[1024]{};
    GetWindowTextW(window.h, text, 1024);
    return {*text ? wstring(text) : fs::path(window.exe).stem().wstring(), {}};
}
static wstring appid(IPropertyStore* store) {
    PROPVARIANT v{};
    wstring id;
    if (store && SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &v)) && v.vt == VT_LPWSTR && v.pwszVal)
        id = v.pwszVal;
    PropVariantClear(&v);
    return id;
}
wstring title(const Pin& p, bool menu) {
    if (p.path == bin)
        return p.name.empty() ? wstring(i18n::tr(L"回收站")) : p.name;
    if (isWeb(p.path))
        return p.name.empty() ? webHost(p.path) : p.name;
    fs::path path(fileTarget(p.path));
    auto attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        auto caption = folderCaption(path);
        if (!p.name.empty())
            caption.name = p.name;
        if (!caption.detail.empty())
            caption.name += (menu ? L"  ·  " : L"\n") + caption.detail;
        return caption.name;
    }
    if (!p.name.empty())
        return p.name;
    auto name = path.stem().wstring();
    return name.empty() ? p.path : name;
}
static HICON shellImage(const wstring& path, SIIGBF flags, int side = 256, SIZE* artwork = nullptr) {
    ComPtr<IShellItemImageFactory> factory;
    HBITMAP bitmap{};
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->GetImage({side, side}, flags, &bitmap)))
        return nullptr;
    BITMAP info{};
    GetObjectW(bitmap, sizeof info, &info);
    if (artwork)
        *artwork = {info.bmWidth, info.bmHeight};
    auto mask = CreateBitmap(info.bmWidth, info.bmHeight, 1, 1, nullptr);
    ICONINFO icon{TRUE, 0, 0, mask, bitmap};
    auto result = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(bitmap);
    return result;
}
Icon fileThumbnail(const fs::path& path) {
    auto icon = std::make_shared<Asset>();
    icon->image = shellImage(path.native(), SIIGBF_THUMBNAILONLY, 128, &icon->artwork);
    return icon->image ? icon : nullptr;
}
static HICON bitmapIcon(const wstring& path) {
    ComPtr<IWICImagingFactory> imaging;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&imaging))) ||
        FAILED(imaging->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || !width || !height)
        return nullptr;

    ComPtr<IWICBitmapSource> source = frame;
    UINT side = std::max(width, height);
    if (side > 256) {
        width = std::max(1u, UINT(uint64_t(width) * 256 / side));
        height = std::max(1u, UINT(uint64_t(height) * 256 / side));
        side = 256;
        ComPtr<IWICFormatConverter> premultiplied;
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(imaging->CreateFormatConverter(&premultiplied)) ||
            FAILED(premultiplied->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
            FAILED(imaging->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(premultiplied.Get(), width, height, WICBitmapInterpolationModeFant)))
            return nullptr;
        source = scaler;
    }
    // DrawIconEx and the renderer's WIC upload each premultiply the HICON's straight alpha.
    ComPtr<IWICFormatConverter> converted;
    vector<BYTE> pixels(width * height * 4);
    if (FAILED(imaging->CreateFormatConverter(&converted)) ||
        FAILED(converted->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(converted->CopyPixels(nullptr, width * 4, UINT(pixels.size()), pixels.data())))
        return nullptr;
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), LONG(side), -LONG(side), 1, 32, BI_RGB}};
    void* bits = nullptr;
    auto color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color)
        return nullptr;
    auto dest = static_cast<BYTE*>(bits);
    std::fill_n(dest, side * side * 4, BYTE{});
    UINT x = (side - width) / 2, y = (side - height) / 2, stride = ((side + 15) / 16) * 2;
    vector<BYTE> maskBits(stride * side, 0xff);
    for (UINT row = 0; row < height; ++row) {
        auto src = pixels.data() + row * width * 4;
        std::copy_n(src, width * 4, dest + ((y + row) * side + x) * 4);
        for (UINT col = 0; col < width; ++col)
            if (src[col * 4 + 3])
                maskBits[(y + row) * stride + (x + col) / 8] &= BYTE(~(0x80 >> ((x + col) % 8)));
    }
    auto mask = CreateBitmap(side, side, 1, 1, maskBits.data());
    ICONINFO icon{TRUE, 0, 0, mask, color};
    auto result = mask ? CreateIconIndirect(&icon) : nullptr;
    if (mask)
        DeleteObject(mask);
    DeleteObject(color);
    return result;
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
    if (!isWeb(p.path) && !_wcsicmp(fs::path(p.path).extension().c_str(), L".lnk")) {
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
        SHDefExtractIconW(path.c_str(), binState ? 32 : 31, 0, &a->image, nullptr, MAKELONG(256, 32));
    }
    bool web = isWeb(p.path);
    auto path = p.icon.empty() ? (web ? wstring{} : fileTarget(p.path)) : p.icon;
    int index = 0;
    if (!p.icon.empty()) {
        auto comma = path.rfind(L',');
        if (comma != wstring::npos) {
            wchar_t* end{};
            auto value = wcstol(path.c_str() + comma + 1, &end, 10);
            if (!*end && end != path.c_str() + comma + 1) {
                index = int(value);
                path.resize(comma);
            }
        }
    }
    auto ext = fs::path(path).extension();
    if (!p.icon.empty())
        for (auto supported : {L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif", L".tiff"})
            if (!_wcsicmp(ext.c_str(), supported)) {
                a->image = bitmapIcon(path);
                break;
            }
    if (!a->image && p.path.starts_with(L"steam://rungameid/")) {
        a->image = steamGameIcon(p, path);
        if (!a->image && !_wcsicmp(ext.c_str(), L".jpg"))
            a->image = shellImage(path, SIIGBF_THUMBNAILONLY);
    }
    // Prefer the embedded, high-resolution application icon without opening Shell image lists.
    if (!a->image && (!_wcsicmp(ext.c_str(), L".exe") || !_wcsicmp(ext.c_str(), L".dll")))
        SHDefExtractIconW(path.c_str(), index, 0, &a->image, nullptr, MAKELONG(256, 32));
    if (!a->image && !_wcsicmp(ext.c_str(), L".ico"))
        a->image = (HICON)LoadImageW(nullptr, path.c_str(), IMAGE_ICON, 256, 256, LR_LOADFROMFILE);
    if (!a->image && web) {
        // Use the registered Internet Shortcut icon without resolving a URL or fetching a favicon.
        SHFILEINFOW info{};
        if (SHGetFileInfoW(L"link.url", FILE_ATTRIBUTE_NORMAL, &info, sizeof info,
                           SHGFI_USEFILEATTRIBUTES | SHGFI_ICON | SHGFI_LARGEICON))
            a->image = info.hIcon;
    }
    if (!a->image && (path.starts_with(apps) || !_wcsicmp(ext.c_str(), L".lnk")))
        a->image = shellImage(path, SIIGBF_ICONONLY);
    if (!a->image && !web) {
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
wstring Loader::jumpAppId(const Pin& pin, const Icon& icon, const vector<Window>& windows) {
    auto path = fileTarget(pin.path);
    if (path.starts_with(apps))
        return path.substr(apps.size());
    if (icon && !icon->id.empty())
        return icon->id;
    if (icon && !icon->target.empty())
        path = icon->target;
    if (!fs::path(path).is_absolute() || _wcsicmp(fs::path(path).extension().c_str(), L".exe"))
        return {};
    for (const auto& window : windows)
        if (!window.id.empty() && samePath(window.exe, path))
            return window.id;
    wchar_t dir[MAX_PATH]{};
    GetWindowsDirectoryW(dir, MAX_PATH);
    if (samePath(path, wstring(dir) + L"\\explorer.exe"))
        return L"Microsoft.Windows.Explorer";
    if (samePath(path, wstring(dir) + L"\\System32\\notepad.exe"))
        return L"Microsoft.WindowsNotepad_8wekyb3d8bbwe!App";
    std::lock_guard guard(lock);
    for (const auto& app : appTargets)
        if (samePath(app.name, path))
            return app.path.substr(apps.size());
    return path;
}
void Loader::start(HWND h) {
    notify = h;
    thread = std::thread([this] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        vector<Icon> previous;
        vector<Pin> sources;
        bool indexed = false;
        std::unique_lock guard(lock);
        for (;;) {
            cv.wait(guard, [this] {
                return quitting || generation != done || scanPending || !dragPath.empty() ||
                       (checkBin && !pending.empty());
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
            if (scanPending && generation == done) {
                scanPending = false;
                bool ids = scanIds;
                guard.unlock();
                auto snapshot = windows(ids);
                guard.lock();
                tasks = std::move(snapshot);
                if (!scanReady)
                    scanReady = PostMessageW(notify, TASKS_READY, 0, 0) != FALSE;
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
                        return old.path == pin.path && old.icon == pin.icon &&
                               old.directory == pin.directory;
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
                // Resolve executable pins after publishing the icons, off the menu thread.
                if (!indexed && IconBatch::enabled) {
                    indexed = true;
                    guard.unlock();
                    auto targets = IconBatch{}.applications(true);
                    guard.lock();
                    appTargets = std::move(targets);
                }
            }
        }
        guard.unlock();
        CoUninitialize();
    });
}
void Loader::requestScan(bool ids) {
    std::lock_guard guard(lock);
    scanPending = true;
    scanIds = ids;
    cv.notify_one();
}
vector<Window> Loader::takeScan() {
    std::lock_guard guard(lock);
    scanReady = false;
    return std::move(tasks);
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
vector<Window> windows(bool needIds, bool folders) {
    struct Scan {
        bool ids;
        vector<Window> result;
    } scan{needIds};
    EnumWindows(
        [](HWND h, LPARAM data) -> BOOL {
            bool tray = !IsWindowVisible(h);
            if (own(h) || (!GetWindowTextLengthW(h) && cls(h) != L"CabinetWClass") ||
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
    if (folders)
        resolveFolders(scan.result);
    return std::move(scan.result);
}
bool matches(const Window& v, const Pin& p, const Icon& a) {
    if (isWeb(p.path) || !p.arguments.empty())
        return false;
    auto& target = a ? a->target : p.path;
    if (p.path.starts_with(L"steam://rungameid/") && !p.directory.empty() &&
        v.exe.size() > p.directory.size() && v.exe[p.directory.size()] == L'\\' &&
        !_wcsnicmp(p.directory.c_str(), v.exe.c_str(), p.directory.size()))
        return true;
    if (!v.folder.empty() && samePath(v.folder, target))
        return true;
    if (p.path.starts_with(apps) && !v.id.empty() && !_wcsicmp(p.path.c_str() + apps.size(), v.id.c_str()))
        return true;
    if (clientMatch(p.path, v.exe) || (a && clientMatch(a->target, v.exe)))
        return true;
    if (a && !a->id.empty() && !v.id.empty()) {
        if (!_wcsicmp(v.id.c_str(), a->id.c_str()))
            return true;
        if (a->id.find(L'!') != wstring::npos)
            return false;
    }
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
                    for (auto& w : windows(false, false)) {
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
static DWORD localAttributes(const fs::path& path) {
    if (!path.is_absolute())
        return INVALID_FILE_ATTRIBUTES;
    auto drive = GetDriveTypeW(path.root_path().c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_CDROM && drive != DRIVE_RAMDISK)
        return INVALID_FILE_ATTRIBUTES;
    return GetFileAttributesW(path.c_str());
}
FileActions fileActions(const Pin& pin) {
    fs::path path(fileTarget(pin.path));
    auto attrs = localAttributes(path);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return {};
    if (attrs & FILE_ATTRIBUTE_DIRECTORY)
        return {path};
    if (!_wcsicmp(path.extension().c_str(), L".lnk")) {
        Pin target{path.wstring()};
        if (!resolveShortcut(target))
            return {path};
        fs::path resolved(fileTarget(target.path));
        attrs = localAttributes(resolved);
        if (attrs == INVALID_FILE_ATTRIBUTES)
            return {path};
        path = std::move(resolved);
    }
    auto ext = path.extension();
    return {path, !(attrs & FILE_ATTRIBUTE_DIRECTORY) &&
                      (!_wcsicmp(ext.c_str(), L".exe") || !_wcsicmp(ext.c_str(), L".com"))};
}
bool openFileLocation(const fs::path& path) {
    PIDLIST_ABSOLUTE item = nullptr;
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr)))
        return false;
    auto hr = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);
    return SUCCEEDED(hr);
}
static SHELLEXECUTEINFOW launchInfo(HWND owner, const Pin& pin, const wstring& path) {
    SHELLEXECUTEINFOW s{sizeof s};
    s.hwnd = owner;
    s.lpFile = path.c_str();
    s.nShow = SW_SHOWNORMAL;
    if (!isWeb(path)) {
        if (!pin.arguments.empty())
            s.lpParameters = pin.arguments.c_str();
        if (!pin.directory.empty() && fs::path(path).is_absolute())
            s.lpDirectory = pin.directory.c_str();
    }
    return s;
}
HRESULT launchAsAdministrator(HWND owner, const Pin& pin) {
    auto path = fileTarget(pin.path);
    auto s = launchInfo(owner, pin, path);
    s.lpVerb = L"runas";
    s.fMask = SEE_MASK_FLAG_NO_UI;
    return ShellExecuteExW(&s) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}
bool launch(HWND owner, const Pin& pin) {
    auto path = fileTarget(pin.path);
    auto s = launchInfo(owner, pin, path);
    if (isWeb(path)) {
        s.lpVerb = L"open";
        return !webHost(path).empty() && ShellExecuteExW(&s);
    }
    if (path.starts_with(apps)) {
        ComPtr<IApplicationActivationManager> a;
        DWORD pid = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER,
                                       IID_PPV_ARGS(&a))) &&
            SUCCEEDED(a->ActivateApplication(path.substr(apps.size()).c_str(), nullptr, AO_NONE, &pid)))
            return true;
    }
    if (fs::path(path).is_absolute() && pin.arguments.empty()) {
        PIDLIST_ABSOLUTE target = nullptr;
        if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &target, 0, nullptr))) {
            s.fMask = SEE_MASK_IDLIST;
            s.lpIDList = target;
            s.lpFile = nullptr;
            bool opened = ShellExecuteExW(&s) != FALSE;
            CoTaskMemFree(target);
            return opened;
        }
    }
    return ShellExecuteExW(&s) != FALSE;
}
bool binFull() {
    SHQUERYRBINFO b{sizeof b};
    return SUCCEEDED(SHQueryRecycleBinW(nullptr, &b)) && b.i64NumItems > 0;
}
void recycle(HWND h, const vector<wstring>& paths) {
    if (MessageBoxW(h, i18n::fmt(L"将 {0} 个项目移至回收站？", {std::to_wstring(paths.size())}).c_str(),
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
        MessageBoxW(h, i18n::tr(L"无法移至回收站。仅支持本地固定磁盘。"), L"PrismDock", MB_ICONWARNING);
    }
}
static FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
HRESULT DropTarget::DragEnter(IDataObject* o, DWORD k, POINTL p, DWORD* effect) {
    web.clear();
    accepted = !allow || allow();
    if (accepted && o->QueryGetData(&format) != S_OK) {
        web = droppedWebLink(o);
        accepted = !web.empty();
        if (accepted && preview)
            preview(web);
        return DragOver(k, p, effect);
    }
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
    if (!accepted || (bin && !web.empty()) || (!bin && canPin && !canPin()))
        *effect = DROPEFFECT_NONE;
    else if (bin)
        *effect &= DROPEFFECT_MOVE;
    else
        *effect = (*effect & DROPEFFECT_COPY) ? DROPEFFECT_COPY : (*effect & DROPEFFECT_LINK);
    return S_OK;
}
HRESULT DropTarget::DragLeave() {
    hover({}, false);
    accepted = false;
    web.clear();
    return S_OK;
}
HRESULT DropTarget::Drop(IDataObject* o, DWORD k, POINTL p, DWORD* effect) {
    DragOver(k, p, effect);
    STGMEDIUM medium{};
    vector<wstring> paths;
    if (*effect && !web.empty())
        paths.push_back(web);
    else if (*effect && SUCCEEDED(o->GetData(&format, &medium))) {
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
