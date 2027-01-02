#pragma once
#include "base.h"
#include "i18n.h"
#include "windowing/policy.h"
#include <unordered_map>

struct Pin {
    wstring path, name, icon, arguments, directory;
    bool operator==(const Pin&) const = default;
};
inline const wstring bin = L"shell:RecycleBinFolder", apps = L"shell:AppsFolder\\";
struct DockVisual {
    int side = 0, size = 50, gap = 9, margin = 10, opacity = 96, bend = 18, blur = 4, tint = 22, theme = 0;
    bool adaptive = false, reflections = true, squircleIcons = true;
    bool operator==(const DockVisual&) const = default;
    bool sameLayout(const DockVisual& other) const {
        return side == other.side && size == other.size && gap == other.gap && margin == other.margin &&
               adaptive == other.adaptive;
    }
};
enum class SingleWindowClick { Minimize, Activate, NewWindow };
enum class FolderClick { Expand, Open };
enum class FolderAction { Bottom, Top, Hidden };
enum class FolderSort { Modified, Name, FoldersFirst };
struct Config : DockVisual {
    static constexpr int defaultRecent = 3;
    static constexpr int defaultPreviewDelay = 360;
    Mode mode = Mode::Desktop;
    // Appearance bits: dark, acrylic, follow system (overrides dark). Values 0–3 preserve legacy choices.
    int appearance = 6, edgeWidth = 1, language = 0;
    bool edge = true, motion = true, eco = false, names = true;
    bool trashHint = true, genie = false, compactMenu = true, overflow = false;
    bool middleLaunch = true, middleClose = true, hoverPreviews = true, peek = true;
    SingleWindowClick singleWindowClick = SingleWindowClick::Minimize;
    FolderClick folderClick = FolderClick::Expand;
    FolderAction folderAction = FolderAction::Bottom;
    FolderSort folderSort = FolderSort::Modified;
    int folderLimit = 7;
    bool folderGrid = false;
    int folderGridCols = 3;
    int folderGridOrder = 0;
    bool appLibrary = false;
    int shortcut = 0, previewDelay = defaultPreviewDelay, edgeDelay = 0;
    bool wheel = true, dragSwitch = true, pinLock = false, digits = true;
    bool progress = false;
    int recent = 0, recentFiles = 8;
    wstring monitor;
    vector<Pin> pins;
    vector<wstring> excluded;
    bool excludes(const wstring& path) const {
        return std::any_of(excluded.begin(), excluded.end(),
                           [&](auto& x) { return !_wcsicmp(x.c_str(), path.c_str()); });
    }
    fs::path file = folder() / L"PrismDock.ini";
    bool load(bool validate = false) {
        // Read the pin and exclusion strings in one pass, including large UTF-16 profiles.
        vector<wchar_t> section(8192);
        while (GetPrivateProfileSectionW(L"Prism", section.data(), DWORD(section.size()), file.c_str()) ==
               section.size() - 2)
            section.resize(section.size() * 2);
        std::unordered_map<std::wstring_view, std::wstring_view> strings;
        for (auto line = section.data(); *line; line += wcslen(line) + 1) {
            auto sep = wcschr(line, L'=');
            if (!sep)
                continue;
            CharLowerBuffW(line, DWORD(sep - line));
            std::wstring_view value(sep + 1);
            // Match GetPrivateProfileStringW's handling of quoted values in older profiles.
            if (value.size() >= 2 && (value.front() == L'"' || value.front() == L'\'') &&
                value.back() == value.front())
                value = value.substr(1, value.size() - 2);
            strings.emplace(std::wstring_view(line, sep - line), value);
        }
        auto get = [&](std::wstring_view key) {
            auto found = strings.find(key);
            return found == strings.end() ? wstring{} : wstring(found->second);
        };
        bool recognized = strings.contains(L"monitor"), valid = true;
        auto n = [&](const wchar_t* k, int d, int a, int b) {
            if (!validate)
                return std::clamp(int(GetPrivateProfileIntW(L"Prism", k, d, file.c_str())), a, b);
            wstring key(k);
            CharLowerBuffW(key.data(), DWORD(key.size()));
            auto found = strings.find(key);
            if (found == strings.end())
                return d;
            recognized = true;
            wstring value(found->second);
            wchar_t* end = nullptr;
            auto number = wcstoll(value.c_str(), &end, 10);
            valid &= end != value.c_str() && *end == L'\0';
            return int(std::clamp(number, static_cast<long long>(a), static_cast<long long>(b)));
        };
        mode = Mode(n(L"mode", 0, 0, 2));
        language = n(L"language", 0, 0, i18n::languageCount - 1);
        side = n(L"side", 0, 0, 3);
        size = n(L"size", 50, 24, 100);
        gap = n(L"gap", 9, 0, 32);
        margin = n(L"margin", 10, 0, 150);
        opacity = n(L"opacity", 96, 25, 100);
        bend = n(L"bend", 18, 0, 42);
        blur = n(L"blur", 4, 0, 24);
        tint = n(L"tint", 22, 0, 95);
        reflections = n(L"iconReflections", 1, 0, 1);
        squircleIcons = n(L"squircleIcons", 1, 0, 1);
        theme = n(L"theme", 0, 0, 2);
        appearance = n(L"appearance", 6, 0, 6);
        edge = n(L"edge", 1, 0, 1);
        edgeWidth = n(L"edgeWidth", 1, 0, 2);
        genie = n(L"genie", 0, 0, 1);
        trashHint = n(L"trashHint", 1, 0, 1);
        shortcut = n(L"shortcut", 0, 0, 4095);
        previewDelay = n(L"previewDelay", defaultPreviewDelay, 0, 1000);
        edgeDelay = n(L"edgeDelay", 0, 0, 500);
        wheel = n(L"wheel", 1, 0, 1);
        dragSwitch = n(L"dragSwitch", 1, 0, 1);
        pinLock = n(L"pinLock", 0, 0, 1);
        digits = n(L"digits", 1, 0, 1);
        progress = n(L"progress", 0, 0, 1);
        middleLaunch = n(L"middleLaunch", 1, 0, 1);
        middleClose = n(L"middleClose", 1, 0, 1);
        hoverPreviews = n(L"hoverPreviews", 1, 0, 1);
        peek = n(L"peek", 1, 0, 1);
        singleWindowClick = SingleWindowClick(n(L"singleWindowClick", 0, 0, 2));
        folderClick = FolderClick(n(L"folderClick", 0, 0, 1));
        folderAction = FolderAction(n(L"folderAction", 0, 0, 2));
        folderSort = FolderSort(n(L"folderSort", 0, 0, 2));
        folderLimit = n(L"folderLimit", 7, 5, 12);
        folderGrid = n(L"folderGrid", 0, 0, 1);
        folderGridCols = n(L"folderGridCols", 3, 2, 5);
        folderGridOrder = n(L"folderGridOrder", 0, 0, 1);
        appLibrary = n(L"appLibrary", 0, 0, 1);
        overflow = n(L"overflow", 0, 0, 1);
        compactMenu = n(L"compactMenu", 1, 0, 1);
        names = n(L"names", 1, 0, 1);
        recent = n(L"recent", defaultRecent, 0, 8);
        recentFiles = n(L"recentFiles", 8, 0, 8);
        adaptive = n(L"adaptive", get(L"size").empty(), 0, 1);
        motion = n(L"motion", 1, 0, 1);
        eco = n(L"eco", 0, 0, 1);
        monitor = get(L"monitor");
        excluded.clear();
        int count = n(L"excluded", 0, 0, 4096);
        for (int i = 0; i < count; i++) {
            auto path = get(L"exclude" + std::to_wstring(i));
            if (!path.empty())
                excluded.push_back(path);
            else if (validate)
                valid = false;
        }
        pins.clear();
        count = n(L"count", 0, 0, 256);
        for (int i = 0; i < count; i++) {
            auto k = std::to_wstring(i);
            auto path = get(L"path" + k);
            if (!path.empty()) {
                auto args = get(L"args" + k);
                // The INI API strips surrounding quotes from values.
                if (args.starts_with(L":"))
                    args.erase(0, 1);
                pins.push_back({path, get(L"name" + k), get(L"icon" + k), args, get(L"dir" + k)});
            } else if (validate)
                valid = false;
        }
        if (pins.empty())
            resetPins();
        return !validate || (valid && recognized);
    }
    void resetPins() {
        wchar_t dir[MAX_PATH];
        GetWindowsDirectoryW(dir, MAX_PATH);
        pins = {{wstring(dir) + L"\\explorer.exe", i18n::tr(L"文件资源管理器")},
                {wstring(dir) + L"\\System32\\notepad.exe", i18n::tr(L"记事本")}};
        for (auto path : {L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
                          L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe"})
            if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
                pins.push_back({path});
                break;
            }
        pins.push_back(
            {L"ms-settings:", i18n::tr(L"设置"), wstring(dir) + L"\\ImmersiveControlPanel\\SystemSettings.exe"});
        pins.push_back({bin, i18n::tr(L"回收站")});
    }
    bool exportTo(const fs::path& destination) const {
        std::error_code error;
        if (fs::equivalent(file, destination, error))
            return false;
        auto tmp = destination;
        tmp += L".new";
        if (!CopyFileW(file.c_str(), tmp.c_str(), TRUE))
            return false;
        if (MoveFileExW(tmp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        DeleteFileW(tmp.c_str());
        return false;
    }
    bool save() const {
        auto tmp = file;
        tmp += L".new";

        std::wstring text = L"\xfeff[Prism]\r\n";
        auto write = [&](const wstring& k, wstring v) {
            std::replace(v.begin(), v.end(), L'\n', L' ');
            std::replace(v.begin(), v.end(), L'\r', L' ');
            text += k + L"=" + v + L"\r\n";
        };
        auto num = [&](const wstring& k, int v) { write(k, std::to_wstring(v)); };
        num(L"mode", int(mode));
        num(L"language", language);
        num(L"side", side);
        num(L"size", size);
        num(L"gap", gap);
        num(L"margin", margin);
        num(L"opacity", opacity);
        num(L"bend", bend);
        num(L"blur", blur);
        num(L"tint", tint);
        num(L"iconReflections", reflections);
        num(L"squircleIcons", squircleIcons);
        num(L"theme", theme);
        if (appearance >= 0)
            num(L"appearance", appearance);
        num(L"edge", edge);
        num(L"edgeWidth", edgeWidth);
        num(L"names", names);
        num(L"genie", genie);
        num(L"trashHint", trashHint);
        num(L"shortcut", shortcut);
        num(L"previewDelay", previewDelay);
        num(L"edgeDelay", edgeDelay);
        num(L"wheel", wheel);
        num(L"dragSwitch", dragSwitch);
        num(L"pinLock", pinLock);
        num(L"digits", digits);
        num(L"progress", progress);
        num(L"middleLaunch", middleLaunch);
        num(L"middleClose", middleClose);
        num(L"hoverPreviews", hoverPreviews);
        num(L"peek", peek);
        num(L"singleWindowClick", int(singleWindowClick));
        num(L"folderClick", int(folderClick));
        num(L"folderAction", int(folderAction));
        num(L"folderSort", int(folderSort));
        num(L"folderLimit", folderLimit);
        num(L"folderGrid", folderGrid);
        num(L"folderGridCols", folderGridCols);
        num(L"folderGridOrder", folderGridOrder);
        num(L"appLibrary", appLibrary);
        num(L"overflow", overflow);
        num(L"compactMenu", compactMenu);
        num(L"recent", recent);
        num(L"recentFiles", recentFiles);
        num(L"excluded", int(excluded.size()));
        for (size_t i = 0; i < excluded.size(); i++)
            write(L"exclude" + std::to_wstring(i), excluded[i]);
        num(L"adaptive", adaptive);
        num(L"eco", eco);
        num(L"motion", motion);
        write(L"monitor", monitor);
        num(L"count", int(pins.size()));
        for (size_t i = 0; i < pins.size(); i++) {
            auto k = std::to_wstring(i);
            auto& p = pins[i];
            write(L"path" + k, p.path);
            write(L"name" + k, p.name);
            write(L"icon" + k, p.icon);
            if (!p.arguments.empty())
                write(L"args" + k, L":" + p.arguments);
            if (!p.directory.empty())
                write(L"dir" + k, p.directory);
        }
        std::ofstream out(tmp, std::ios::binary);
        out.write(reinterpret_cast<const char*>(text.data()), text.size() * sizeof(wchar_t));
        out.close();
        return out.good() &&
               MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
};
inline bool startup(bool change = false, bool enable = false) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr,
                        0, KEY_QUERY_VALUE | (change ? KEY_SET_VALUE : 0), nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
        return false;
    const auto name = L"PrismDock";
    wchar_t exe[32768]{};
    GetModuleFileNameW(nullptr, exe, 32768);
    wstring cmd = L"\"" + wstring(exe) + L"\"";
    LONG rc;
    if (!change)
        rc = RegQueryValueExW(key, name, nullptr, nullptr, nullptr, nullptr);
    else if (enable)
        rc = RegSetValueExW(key, name, 0, REG_SZ, (BYTE*)cmd.c_str(), DWORD((cmd.size() + 1) * 2));
    else {
        rc = RegDeleteValueW(key, name);
        if (rc == ERROR_FILE_NOT_FOUND)
            rc = 0;
    }
    RegCloseKey(key);
    return rc == 0;
}
