#pragma once
#include "integration.h"
#include <iomanip>
#include <sstream>

namespace integration {
// Steam stores the library list and each installed title as UTF-8 KeyValues.
template <class F> static void readSteamFields(const fs::path& file, F field) {
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string key, value;
        if (row >> std::quoted(key) >> std::quoted(value)) {
            wstring text(value.size(), L'\0');
            text.resize(MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), text.data(),
                                            int(text.size())));
            field(key, text);
        }
    }
}
static fs::path steamRoot() {
    wchar_t path[MAX_PATH]{};
    DWORD size = sizeof path;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, path,
                     &size)) {
        size = sizeof path;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Valve\\Steam", L"InstallPath",
                         RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, path, &size))
            return {};
    }
    return fs::path(path).make_preferred();
}
vector<Pin> steamApps() {
    vector<Pin> result;
    auto root = steamRoot();
    if (root.empty())
        return result;
    vector<fs::path> libraries{root};
    readSteamFields(root / L"steamapps/libraryfolders.vdf", [&](auto& key, auto value) {
        if (key == "path" && fs::path(value).is_absolute() && !samePath(value, root.native()))
            libraries.emplace_back(value);
    });
    for (auto& library : libraries) {
        auto dir = library / L"steamapps";
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            auto file = it->path();
            if (file.extension() != L".acf" || !file.filename().native().starts_with(L"appmanifest_"))
                continue;
            wstring id, name, folder;
            readSteamFields(file, [&](auto& key, auto value) {
                if (key == "appid" && id.empty())
                    id = value;
                if (key == "name" && name.empty())
                    name = value;
                if (key == "installdir" && folder.empty())
                    folder = value;
            });
            if (id.empty() || id.find_first_not_of(L"0123456789") != wstring::npos || id == L"228980" ||
                name.empty() || folder.empty())
                continue;
            auto installed = dir / L"common" / folder;
            std::error_code error;
            if (!fs::is_directory(installed, error))
                continue;
            Pin pin{L"steam://rungameid/" + id, name};
            pin.directory = installed.make_preferred().wstring();
            auto cache = root / L"appcache/librarycache" / id;
            for (fs::directory_iterator image(cache, error); !error && image != end; image.increment(error)) {
                auto path = image->path();
                if (path.extension() == L".jpg" && path.stem().native().size() == 40) {
                    pin.icon = path.make_preferred().wstring();
                    break;
                }
            }
            if (pin.icon.empty())
                pin.icon = (root / L"steam.exe").wstring();
            result.push_back(std::move(pin));
        }
    }
    return result;
}
static HICON steamIcon(const wstring& path) {
    ComPtr<IShellItemImageFactory> factory;
    HBITMAP bitmap{};
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->GetImage({96, 96}, SIIGBF_THUMBNAILONLY, &bitmap)))
        return nullptr;
    BITMAP info{};
    GetObjectW(bitmap, sizeof info, &info);
    auto mask = CreateBitmap(info.bmWidth, info.bmHeight, 1, 1, nullptr);
    ICONINFO icon{TRUE, 0, 0, mask, bitmap};
    auto result = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(bitmap);
    return result;
}
} // namespace integration
