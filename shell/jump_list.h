#pragma once
#include "integration.h"
#include <objectarray.h>
#include <propkey.h>
#include <shlwapi.h>

namespace integration::jump {
// Shell ABI reference: Open-Shell, Src/StartMenu/StartMenuDLL/JumpLists.cpp.
// Windows 10/11 Shell extensions, queried only by their known interface IDs.
// Keep the documented IApplicationDocumentLists path available independently.
struct Category {
    int kind;
    union {
        PWSTR label;
        int standard;
    };
    UINT count;
    DWORD reserved[10];
};
struct Categories : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Reserved0() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetAppID(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved2() = 0;
    virtual HRESULT STDMETHODCALLTYPE Count(UINT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Describe(UINT, int, Category*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved5() = 0;
    virtual HRESULT STDMETHODCALLTYPE Read(UINT, REFIID, void**) = 0;
};
struct Automatic : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Initialize(PCWSTR, PCWSTR, PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved1() = 0;
    virtual HRESULT STDMETHODCALLTYPE Read(int, UINT, UINT, REFIID, void**) = 0;
};
constexpr GUID categoriesId{0x507101cd, 0xf6ad, 0x46c8, {0x8e, 0x20, 0xee, 0xb9, 0xe6, 0xba, 0xc4, 0x7f}};
constexpr GUID automaticClass{0xf0ae1542, 0xf497, 0x484b, {0xa1, 0x75, 0xa2, 0x0d, 0xb0, 0x91, 0x44, 0xba}};
constexpr GUID automaticId{0xe9c5ef8d, 0xfd41, 0x4f72, {0xba, 0x87, 0xeb, 0x03, 0xba, 0xd5, 0x81, 0x7c}};

inline wstring property(IPropertyStore* properties, const PROPERTYKEY& key) {
    PROPVARIANT value{};
    wstring text;
    if (properties && SUCCEEDED(properties->GetValue(key, &value))) {
        if (value.vt == VT_LPWSTR && value.pwszVal)
            text = value.pwszVal;
        if (value.vt == VT_BSTR && value.bstrVal)
            text = value.bstrVal;
    }
    PropVariantClear(&value);
    return text;
}

class List {
    static constexpr UINT first = 0x3000;
    wstring appId;
    vector<ComPtr<IUnknown>> entries;
    static wstring caption(IUnknown* object) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&item)))) {
            PWSTR name{};
            if (FAILED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)))
                return {};
            wstring text(name);
            CoTaskMemFree(name);
            return text;
        }
        ComPtr<IPropertyStore> store;
        if (FAILED(object->QueryInterface(IID_PPV_ARGS(&store))))
            return {};
        auto text = property(store.Get(), PKEY_Title);
        if (text.empty())
            text = property(store.Get(), {PKEY_AppUserModel_ID.fmtid, 27});
        return text;
    }
    void group(HMENU parent, const wstring& heading, IObjectArray* objects) {
        UINT count{};
        if (!objects || FAILED(objects->GetCount(&count)))
            return;
        auto start = entries.size();
        for (UINT i = 0; i < count && entries.size() - start < 10; ++i) {
            ComPtr<IUnknown> obj;
            if (FAILED(objects->GetAt(i, IID_PPV_ARGS(&obj))))
                continue;
            auto text = caption(obj.Get());
            if (text.empty())
                continue;
            if (entries.size() == start) {
                if (start)
                    AppendMenuW(parent, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(parent, MF_GRAYED, 0, heading.c_str());
            }
            if (text.size() > 58)
                text = text.substr(0, 38) + L"…" + text.substr(text.size() - 16);
            for (size_t pos = 0; (pos = text.find(L'&', pos)) != wstring::npos; pos += 2)
                text.insert(pos, 1, L'&');
            AppendMenuW(parent, MF_STRING, first + entries.size(), text.c_str());
            entries.push_back(std::move(obj));
        }
    }
    void documents(HMENU parent, APPDOCLISTTYPE kind) {
        ComPtr<IApplicationDocumentLists> lists;
        ComPtr<IObjectArray> values;
        if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationDocumentLists, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&lists))) &&
            SUCCEEDED(lists->SetAppID(appId.c_str())) &&
            SUCCEEDED(lists->GetList(kind, 10, IID_PPV_ARGS(&values))))
            group(parent, kind == ADLT_RECENT ? L"最近使用" : L"常用", values.Get());
    }
    void load(HMENU parent) {
        ComPtr<Automatic> automatic;
        ComPtr<IObjectCollection> pins;
        if (SUCCEEDED(CoCreateInstance(automaticClass, nullptr, CLSCTX_INPROC_SERVER, automaticId,
                                       reinterpret_cast<void**>(automatic.GetAddressOf()))) &&
            SUCCEEDED(automatic->Initialize(appId.c_str(), nullptr, nullptr)) &&
            SUCCEEDED(automatic->Read(0, 10, 1, IID_PPV_ARGS(&pins))))
            group(parent, L"已固定", pins.Get());

        ComPtr<Categories> categories;
        UINT count{};
        if (SUCCEEDED(CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER, categoriesId,
                                       reinterpret_cast<void**>(categories.GetAddressOf()))) &&
            SUCCEEDED(categories->SetAppID(appId.c_str())))
            categories->Count(&count);
        if (!count) {
            documents(parent, ADLT_RECENT);
            if (entries.empty())
                documents(parent, ADLT_FREQUENT);
            return;
        }
        ComPtr<IObjectCollection> tasks;
        for (UINT i = 0; i < count; ++i) {
            Category category{};
            if (FAILED(categories->Describe(i, 1, &category)))
                continue;
            if (category.kind == 2) {
                categories->Read(i, IID_PPV_ARGS(tasks.ReleaseAndGetAddressOf()));
            } else if (category.kind == 1) {
                if (category.standard == 1 || category.standard == 2)
                    documents(parent, category.standard == 1 ? ADLT_FREQUENT : ADLT_RECENT);
            } else if (category.kind == 0) {
                wchar_t name[256]{};
                if (category.label) {
                    SHLoadIndirectString(category.label, name, 256, nullptr);
                    CoTaskMemFree(category.label);
                }
                ComPtr<IObjectCollection> items;
                if (SUCCEEDED(categories->Read(i, IID_PPV_ARGS(&items))))
                    group(parent, *name ? name : L"应用项目", items.Get());
            }
        }
        group(parent, L"任务", tasks.Get());
    }

    ComPtr<IAssocHandler> handlerFor(IShellItem* item) const {
        SFGAOF folder{};
        if (FAILED(item->GetAttributes(SFGAO_FOLDER, &folder)) || folder)
            return {};
        PWSTR path{};
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            return {};
        auto extension = fs::path(path).extension();
        CoTaskMemFree(path);
        ComPtr<IEnumAssocHandlers> handlers;
        if (extension.empty() || FAILED(SHAssocEnumHandlers(extension.c_str(), ASSOC_FILTER_NONE, &handlers)))
            return {};
        ComPtr<IAssocHandler> handler;
        ULONG fetched{};
        while (handlers->Next(1, handler.ReleaseAndGetAddressOf(), &fetched) == S_OK) {
            ComPtr<IObjectWithAppUserModelID> identity;
            PWSTR id{};
            if (FAILED(handler.As(&identity)) || FAILED(identity->GetAppID(&id)))
                continue;
            bool match = id && !_wcsicmp(id, appId.c_str());
            CoTaskMemFree(id);
            if (match)
                return handler;
        }
        return {};
    }

    HRESULT open(HWND owner, IUnknown* object) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&item)))) {
            if (auto handler = handlerFor(item.Get())) {
                ComPtr<IDataObject> data;
                if (SUCCEEDED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data))))
                    return handler->Invoke(data.Get());
            }
            PIDLIST_ABSOLUTE pidl{};
            HRESULT hr = SHGetIDListFromObject(item.Get(), &pidl);
            if (FAILED(hr))
                return hr;
            SHELLEXECUTEINFOW info{sizeof info};
            info.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_LOG_USAGE;
            info.hwnd = owner;
            info.nShow = SW_SHOWNORMAL;
            info.lpIDList = pidl;
            if (!ShellExecuteExW(&info))
                hr = HRESULT_FROM_WIN32(GetLastError());
            CoTaskMemFree(pidl);
            return hr;
        }
        ComPtr<IPropertyStore> store;
        if (appId.find(L'!') != wstring::npos && SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&store)))) {
            auto args = property(store.Get(), {PKEY_AppUserModel_ID.fmtid, 20});
            if (!args.empty()) {
                ComPtr<IApplicationActivationManager> manager;
                auto hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&manager));
                if (FAILED(hr))
                    return hr;
                DWORD pid{};
                return manager->ActivateApplication(appId.c_str(), args.c_str(), AO_NONE, &pid);
            }
        }
        ComPtr<IContextMenu> context;
        auto hr = object->QueryInterface(IID_PPV_ARGS(&context));
        if (FAILED(hr))
            return hr;
        auto verbs = CreatePopupMenu();
        hr = context->QueryContextMenu(verbs, 0, 1, 0x7fff, CMF_DEFAULTONLY);
        UINT id = GetMenuDefaultItem(verbs, FALSE, 0);
        DestroyMenu(verbs);
        if (FAILED(hr) || id == UINT(-1) || !id)
            return E_FAIL;
        CMINVOKECOMMANDINFO info{sizeof info};
        info.hwnd = owner;
        info.lpVerb = MAKEINTRESOURCEA(id - 1);
        info.nShow = SW_SHOWNORMAL;
        return context->InvokeCommand(&info);
    }

  public:
    HMENU append(HMENU root, wstring id) {
        if (id.empty())
            return root;
        appId = std::move(id);
        auto popup = CreatePopupMenu();
        load(popup);
        if (entries.empty()) {
            DestroyMenu(popup);
            return root;
        }
        AppendMenuW(root, MF_POPUP, UINT_PTR(popup), L"跳转列表");
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        return popup;
    }
    bool invoke(HWND owner, UINT id) {
        if (id < first || id - first >= entries.size())
            return false;
        auto hr = open(owner, entries[id - first].Get());
        if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
            MessageBoxW(owner, L"无法打开这个跳转列表项目。", L"PrismDock", MB_ICONWARNING);
        return true;
    }
};
} // namespace integration::jump
