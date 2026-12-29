#include "integration.h"
#include <winhttp.h>
#include <sstream>
#include <shlwapi.h>

namespace integration {
bool isWeb(const wstring& path) {
    return !_wcsnicmp(path.c_str(), L"https:", 6) || !_wcsnicmp(path.c_str(), L"http:", 5);
}
wstring webHost(const wstring& url) {
    if (!isWeb(url) || url.size() > 8190 || url.find_first_of(L" \t\r\n\\") != wstring::npos)
        return {};
    URL_COMPONENTS parts{sizeof parts};
    parts.dwHostNameLength = parts.dwUserNameLength = parts.dwPasswordLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &parts) || !parts.dwHostNameLength ||
        parts.dwUserNameLength || parts.dwPasswordLength)
        return {};
    return wstring(parts.lpszHostName, parts.dwHostNameLength);
}

static wstring trim(wstring value) {
    auto first = value.find_first_not_of(L" \t\r\n");
    if (first == wstring::npos)
        return {};
    return value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
}

static wstring decodeBytes(const char* bytes, int length) {
    wstring text(length, 0);
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, length, text.data(), length);
    if (!size)
        size = MultiByteToWideChar(CP_ACP, 0, bytes, length, text.data(), length);
    text.resize(size);
    return text;
}

static wstring iconLocation(const fs::path& file, const wstring& icon, int index) {
    if (icon.empty())
        return {};
    wchar_t path[32768]{};
    auto count = ExpandEnvironmentStringsW(icon.c_str(), path, 32768);
    if (!count || count > 32768 || PathIsURLW(path) || PathIsUNCW(path))
        return {};
    auto local = (file.parent_path() / path).lexically_normal().wstring();
    if (samePath(file.native(), local))
        return {};
    return index ? local + L"," + std::to_wstring(index) : local;
}

// Browser exports may use UTF-8 without a BOM. The profile API treats those bytes as ANSI.
static bool internetShortcut(const fs::path& file, Pin& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return false;
    std::string bytes(65537, 0);
    in.read(bytes.data(), bytes.size());
    if (in.gcount() >= 65537)
        return false;
    bytes.resize(in.gcount());
    wstring text;
    if (bytes.starts_with("\xff\xfe")) {
        if (bytes.size() % 2)
            return false;
        text.resize(bytes.size() / 2 - 1);
        memcpy(text.data(), bytes.data() + 2, bytes.size() - 2);
    } else {
        if (bytes.starts_with("\xef\xbb\xbf"))
            bytes.erase(0, 3);
        text = decodeBytes(bytes.data(), int(bytes.size()));
    }
    if (text.find(L'\0') != wstring::npos)
        return false;
    bool section = false;
    int index = 0;
    std::wistringstream lines(text);
    for (wstring line; std::getline(lines, line);) {
        line = trim(line);
        if (line.starts_with(L"["))
            section = !_wcsicmp(line.c_str(), L"[InternetShortcut]");
        auto eq = line.find(L'=');
        if (!section || eq == wstring::npos)
            continue;
        auto key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
            value = value.substr(1, value.size() - 2);
        if (!_wcsicmp(key.c_str(), L"URL"))
            out.path = value;
        else if (!_wcsicmp(key.c_str(), L"IconFile"))
            out.icon = value;
        else if (!_wcsicmp(key.c_str(), L"IconIndex"))
            index = _wtoi(value.c_str());
    }
    if (!PathIsURLW(out.path.c_str()))
        return false;
    for (auto bad : {L"javascript:", L"vbscript:", L"data:"})
        if (!_wcsnicmp(out.path.c_str(), bad, wcslen(bad)))
            return false;
    out.icon = iconLocation(file, out.icon, index);
    if (out.path.starts_with(L"steam://rungameid/"))
        for (auto& game : steamApps())
            if (samePath(game.path, out.path)) {
                out.directory = game.directory;
                if (out.icon.empty())
                    out.icon = game.icon;
                break;
            }
    return true;
}
wstring droppedWebLink(IDataObject* data) {
    static const CLIPFORMAT wide = CLIPFORMAT(RegisterClipboardFormatW(L"UniformResourceLocatorW"));
    static const CLIPFORMAT ansi = CLIPFORMAT(RegisterClipboardFormatW(L"UniformResourceLocator"));
    static const CLIPFORMAT moz = CLIPFORMAT(RegisterClipboardFormatW(L"text/x-moz-url"));
    for (CLIPFORMAT type : {wide, moz, CLIPFORMAT(CF_UNICODETEXT), ansi, CLIPFORMAT(CF_TEXT)}) {
        FORMATETC format{type, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        if (data->QueryGetData(&format) != S_OK || FAILED(data->GetData(&format, &medium)))
            continue;
        auto count = GlobalSize(medium.hGlobal);
        wstring url;
        if (auto raw = GlobalLock(medium.hGlobal)) {
            if (type == ansi || type == CF_TEXT) {
                auto text = static_cast<const char*>(raw);
                auto n = strnlen(text, std::min<size_t>(count, 8192));
                if (n && n < 8192)
                    url = decodeBytes(text, int(n));
            } else {
                auto text = static_cast<const wchar_t*>(raw);
                auto n = wcsnlen(text, std::min<size_t>(count / sizeof(wchar_t), 8192));
                if (n < 8192)
                    url.assign(text, n);
            }
            GlobalUnlock(medium.hGlobal);
        }
        ReleaseStgMedium(&medium);
        if (type == moz)
            url = url.substr(0, url.find_first_of(L"\r\n"));
        url = trim(url);
        if (!webHost(url).empty())
            return url;
    }
    return {};
}

static bool shellShortcut(const fs::path& original, Pin& result) {
    wchar_t value[8192]{};
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link.As(&file)) || FAILED(file->Load(original.c_str(), STGM_READ)))
        return false;
    if (SUCCEEDED(link->GetPath(value, 8192, nullptr, 0)))
        result.path = value;
    if (result.path.empty()) {
        PIDLIST_ABSOLUTE pidl{};
        PWSTR target{};
        if (SUCCEEDED(link->GetIDList(&pidl)) && pidl &&
            SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &target))) {
            result.path = target;
            CoTaskMemFree(target);
        }
        CoTaskMemFree(pidl);
    }
    if (result.path.empty() || samePath(result.path, original.native()))
        return false;
    if (link->GetArguments(value, 8192) == S_OK)
        result.arguments = value;
    if (link->GetWorkingDirectory(value, 8192) == S_OK)
        result.directory = value;
    int index{};
    if (link->GetIconLocation(value, 8192, &index) == S_OK)
        result.icon = iconLocation(original, value, index);

    return result.arguments.size() < 8190 && result.path.size() < 8191;
}

bool resolveShortcut(Pin& pin) {
    Pin current = pin;
    std::set<wstring> visited;
    while (!isWeb(current.path)) {
        fs::path file(current.path);
        auto ext = file.extension();
        bool shell = !_wcsicmp(ext.c_str(), L".lnk");
        if (!file.is_absolute() ||
            (!shell && _wcsicmp(ext.c_str(), L".url") && _wcsicmp(ext.c_str(), L".website")))
            break;
        auto attr = GetFileAttributesW(file.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
            break;
        if (visited.size() >= 16 || !visited.insert(current.path).second)
            return false;
        Pin next;
        if (!(shell ? shellShortcut(file, next) : internetShortcut(file, next)))
            return false;
        next.name = current.name.empty() ? file.stem().wstring() : current.name;
        if (!current.icon.empty())
            next.icon = current.icon;
        if (!current.directory.empty())
            next.directory = current.directory;
        if (!current.arguments.empty()) {
            if (!next.arguments.empty())
                return false;
            next.arguments = current.arguments;
        }
        current = std::move(next);
    }
    if (isWeb(current.path)) {
        auto host = webHost(current.path);
        if (host.empty())
            return false;
        if (current.name.empty())
            current.name = host;
    }
    pin = std::move(current);
    return true;
}
} // namespace integration
