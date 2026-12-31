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
// Old pins store Steam's 32 px library JPEG or the client shortcut icon.
// Upgrade those at load time, without replacing a user's custom icon or launch URI.
static HICON steamGameIcon(const Pin& pin, const fs::path& icon) {
    if (pin.directory.empty() || !fs::path(pin.directory).is_absolute())
        return nullptr;
    if (!pin.icon.empty()) {
        auto root = steamRoot();
        auto id = pin.path.substr(wcslen(L"steam://rungameid/"));
        auto folder = icon.parent_path().make_preferred();
        bool cached = icon.stem().native().size() == 40 &&
                      (samePath(folder.native(), (root / L"steam" / L"games").native()) ||
                       samePath(folder.native(), (root / L"appcache" / L"librarycache" / id).native()));
        if (!cached && !samePath(icon.native(), (root / L"steam.exe").native()))
            return nullptr;
    }

    // Only inspect the install root and common binary directories. Never run a candidate.
    for (auto subdir : {L"", L"bin/x64", L"bin", L"Binaries/Win64"}) {
        fs::path candidate;
        std::error_code ec;
        for (fs::directory_iterator it(fs::path(pin.directory) / subdir, ec), end; !ec && it != end;
             it.increment(ec)) {
            auto file = it->path();
            if (_wcsicmp(file.extension().c_str(), L".exe"))
                continue;
            auto name = file.stem().wstring();
            CharLowerBuffW(name.data(), DWORD(name.size()));
            if (name.find(L"install") != wstring::npos || name.find(L"setup") != wstring::npos ||
                name.find(L"crash") != wstring::npos || name.find(L"reporter") != wstring::npos ||
                name.find(L"launcher") != wstring::npos || name.starts_with(L"unins"))
                continue;
            if (!candidate.empty()) {
                candidate.clear();
                break;
            }
            candidate = file;
        }
        if (!candidate.empty()) {
            HICON image{};
            SHDefExtractIconW(candidate.c_str(), 0, 0, &image, nullptr, MAKELONG(256, 32));
            if (image)
                return image;
        }
    }
    return nullptr;
}
} // namespace integration
