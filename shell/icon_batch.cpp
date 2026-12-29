#include "icon_batch.h"
#include <propkey.h>
namespace integration {
struct IconBatch::Slot {
    wchar_t path[8192], custom[8192], target[32768];
    HICON image;
    enum { Stop, Read, Next, NextTarget } operation;
};

bool IconBatch::start() {
    if (!enabled)
        return false;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    section = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(Slot), nullptr);
    request = CreateEventW(&sa, FALSE, FALSE, nullptr);
    ready = CreateEventW(&sa, FALSE, FALSE, nullptr);
    if (!section || !request || !ready)
        return false;
    slot = static_cast<Slot*>(MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, sizeof(Slot)));
    if (!slot)
        return false;

    // Inherit only this private transfer slot and its two hand-off events.
    HANDLE handles[]{section, request, ready};
    STARTUPINFOEXW info{};
    info.StartupInfo.cb = sizeof info;
    SIZE_T length = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &length);
    vector<BYTE> storage(length);
    info.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(info.lpAttributeList, 1, 0, &length))
        return false;
    PROCESS_INFORMATION child{};
    wchar_t exe[32768]{};
    GetModuleFileNameW(nullptr, exe, 32768);
    wstring args = L"\"" + wstring(exe) + L"\" --resolve-icons";
    for (auto h : handles)
        args += L" " + std::to_wstring(UINT_PTR(h));
    if (UpdateProcThreadAttribute(info.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                  sizeof handles, nullptr, nullptr) &&
        CreateProcessW(exe, args.data(), nullptr, nullptr, TRUE,
                       EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr, &info.StartupInfo,
                       &child)) {
        process = child.hProcess;
        CloseHandle(child.hThread);
    }
    DeleteProcThreadAttributeList(info.lpAttributeList);
    return process != nullptr;
}

Icon IconBatch::resolve(const Pin& pin) {
    if (pin.path.size() >= _countof(Slot::path) || pin.icon.size() >= _countof(Slot::custom))
        return {};
    if (!section && !start())
        return {};
    if (!process)
        return {};
    wcscpy_s(slot->path, pin.path.c_str());
    wcscpy_s(slot->custom, pin.icon.c_str());
    slot->operation = Slot::Read;
    if (!transfer())
        return {};
    // Copy before the next request releases the helper's USER object.
    auto icon = std::make_shared<Asset>();
    icon->image = CopyIcon(slot->image);
    if (!icon->image)
        return {};
    icon->path = pin.path;
    icon->id = pin.path.substr(apps.size());
    icon->target = slot->target;
    return icon;
}

bool IconBatch::transfer() {
    SetEvent(request);
    HANDLE wait[]{ready, process};
    if (WaitForMultipleObjects(2, wait, FALSE, 6000) != WAIT_OBJECT_0) {
        CloseHandle(process);
        process = nullptr;
        return {};
    }
    return true;
}

static ComPtr<IEnumShellItems> applicationsFolder() {
    ComPtr<IShellItem> root;
    ComPtr<IEnumShellItems> it;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&root))))
        root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&it));
    return it;
}
static Pin nextApp(IEnumShellItems* it, bool targets) {
    ComPtr<IShellItem> item;
    while (it && it->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        PWSTR name = nullptr, id = nullptr;
        Pin pin;
        if (targets) {
            ComPtr<IShellItem2> app;
            if (SUCCEEDED(item.As(&app)))
                app->GetString(PKEY_Link_TargetParsingPath, &name);
        } else
            item->GetDisplayName(SIGDN_NORMALDISPLAY, &name);
        if (name && *name && wcslen(name) < 32768 &&
            SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id)) &&
            apps.size() + wcslen(id) < 8192)
            pin = {apps + id, name};
        CoTaskMemFree(name);
        CoTaskMemFree(id);
        if (!pin.path.empty())
            return pin;
    }
    return {};
}
vector<Pin> IconBatch::applications(bool targets) {
    vector<Pin> result;
    if (!section && start()) {
        slot->operation = targets ? Slot::NextTarget : Slot::Next;
        while (transfer()) {
            if (!slot->path[0])
                return result;
            result.push_back({slot->path, slot->target});
        }
        result.clear();
    }
    auto items = applicationsFolder();
    for (;;) {
        auto pin = nextApp(items.Get(), targets);
        if (pin.path.empty())
            return result;
        result.push_back(std::move(pin));
    }
}

IconBatch::~IconBatch() {
    if (process) {
        slot->operation = Slot::Stop;
        SetEvent(request);
    }
    if (slot)
        UnmapViewOfFile(slot);
    for (auto h : {process, ready, request, section})
        if (h)
            CloseHandle(h);
}

int IconBatch::run(const wchar_t* args) {
    UINT_PTR map = 0, in = 0, out = 0;
    if (swscanf_s(args, L"--resolve-icons %llu %llu %llu", &map, &in, &out) != 3)
        return 1;
    auto shared = static_cast<Slot*>(MapViewOfFile(HANDLE(map), FILE_MAP_WRITE, 0, 0, sizeof(Slot)));
    if (!shared)
        return 1;
    Icon last;
    ComPtr<IEnumShellItems> items;
    while (WaitForSingleObject(HANDLE(in), 6000) == WAIT_OBJECT_0 && shared->operation != Slot::Stop) {
        if (shared->operation == Slot::Next || shared->operation == Slot::NextTarget) {
            if (!items)
                items = applicationsFolder();
            Pin pin = nextApp(items.Get(), shared->operation == Slot::NextTarget);
            wcscpy_s(shared->path, pin.path.c_str());
            wcscpy_s(shared->target, pin.name.c_str());
            SetEvent(HANDLE(out));
            continue;
        }
        Pin pin{shared->path, L"", shared->custom};
        if (!pin.path.starts_with(apps))
            break;
        last = load(pin);
        wcscpy_s(shared->target, last->target.c_str());
        shared->image = last->image;
        SetEvent(HANDLE(out));
    }
    UnmapViewOfFile(shared);
    return 0;
}
} // namespace integration
