#include "update.h"
#include "core/i18n.h"
#include "prism_install_update.h"
#include <cstdio>
#include <wincrypt.h>
#include <winhttp.h>

namespace settings {
std::optional<Version> parseVersion(std::wstring_view text) {
    Version numbers{};
    for (int i = 0; i < 3; i++) {
        if (i) {
            if (!text.starts_with(L'.'))
                return {};
            text.remove_prefix(1);
        }
        if (text.empty() || text.front() < L'0' || text.front() > L'9')
            return {};
        while (!text.empty() && text.front() >= L'0' && text.front() <= L'9') {
            if (numbers[i] > 99999)
                return {};
            numbers[i] = 10 * numbers[i] + text.front() - L'0';
            text.remove_prefix(1);
        }
    }
    if (!text.empty())
        return {};
    return numbers;
}

wstring formatVersion(Version v) {
    return std::to_wstring(v[0]) + L"." + std::to_wstring(v[1]) + L"." + std::to_wstring(v[2]);
}

wstring formatBytes(uint64_t bytes) {
    wchar_t buf[64]{};
    if (bytes < 1024) {
        swprintf(buf, 64, L"%llu B", static_cast<unsigned long long>(bytes));
        return buf;
    }
    if (bytes < 1024ULL * 1024ULL) {
        double kb = bytes / 1024.0;
        if (kb < 100.0)
            swprintf(buf, 64, L"%.1f KB", kb);
        else
            swprintf(buf, 64, L"%.0f KB", kb);
        return buf;
    }
    double mb = bytes / (1024.0 * 1024.0);
    swprintf(buf, 64, L"%.1f MB", mb);
    return buf;
}

namespace {
wstring utf8ToWide(std::string_view text) {
    if (text.empty())
        return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    if (needed <= 0)
        return {};
    wstring out(size_t(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), needed);
    return out;
}

bool parseInt64(std::string_view text, int64_t& value) {
    if (text.empty())
        return false;
    bool neg = false;
    if (text.front() == '-') {
        neg = true;
        text.remove_prefix(1);
    }
    if (text.empty())
        return false;
    uint64_t acc = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9')
            return false;
        acc = acc * 10 + uint64_t(ch - '0');
    }
    value = neg ? -int64_t(acc) : int64_t(acc);
    return true;
}

wstring escapePowerShellSingleQuoted(const wstring& input) {
    wstring out;
    out.reserve(input.size() + 8);
    for (wchar_t ch : input) {
        if (ch == L'\'')
            out += L"''";
        else
            out += ch;
    }
    return out;
}

struct Internet {
    HINTERNET h;
    ~Internet() {
        if (h)
            WinHttpCloseHandle(h);
    }
};
// Ask GitHub for the stable tag, not an asset or a user-supplied redirect.
std::optional<Version> fetch() {
    Internet session{WinHttpOpen(L"PrismDock", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h || !WinHttpSetTimeouts(session.h, 4000, 5000, 5000, 7000))
        return {};
    Internet server{WinHttpConnect(session.h, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!server.h)
        return {};
    Internet request{WinHttpOpenRequest(server.h, L"HEAD", L"/Qrzzzz/PrismDock/releases/latest", nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE)};
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!request.h || !WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy) ||
        !WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr))
        return {};
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                             &status, &size, nullptr) ||
        (status != 302 && status != 301 && status != 307))
        return {};
    wchar_t location[512]{};
    size = sizeof location;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_LOCATION, nullptr, location, &size, nullptr))
        return {};
    constexpr std::wstring_view prefix = L"https://github.com/Qrzzzz/PrismDock/releases/tag/v";
    std::wstring_view url(location);
    if (!url.starts_with(prefix))
        return {};
    return parseVersion(url.substr(prefix.size()));
}
} // namespace

bool parseUpdateProgress(std::string_view text, UpdateProgress& progress) {
    int step = -1;
    std::string_view state;
    int percent = -1;
    uint64_t downloaded = 0, total = 0, speed = 0;
    std::string_view detail;
    bool complete = false;

    while (!text.empty()) {
        size_t nl = text.find('\n');
        std::string_view line = nl == std::string_view::npos ? text : text.substr(0, nl);
        if (nl == std::string_view::npos)
            text = {};
        else
            text.remove_prefix(nl + 1);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        size_t eq = line.find('=');
        if (eq == std::string_view::npos)
            continue;
        auto key = line.substr(0, eq);
        auto val = line.substr(eq + 1);
        int64_t num = 0;
        if (key == "step" && parseInt64(val, num))
            step = int(num);
        else if (key == "state")
            state = val;
        else if (key == "percent" && parseInt64(val, num))
            percent = int(std::clamp<int64_t>(num, -1, 100));
        else if (key == "downloaded" && parseInt64(val, num) && num >= 0)
            downloaded = uint64_t(num);
        else if (key == "total" && parseInt64(val, num) && num >= 0)
            total = uint64_t(num);
        else if (key == "speed" && parseInt64(val, num) && num >= 0)
            speed = uint64_t(num);
        else if (key == "detail")
            detail = val;
        else if (key == "end" && val == "1")
            complete = true;
    }

    if (!complete || step < 0 || step >= UpdateProgress::stepCount || (state != "running" && state != "error"))
        return false;

    bool failed = state == "error";
    progress.phase = failed ? UpdateProgress::Failed : UpdateProgress::Running;
    progress.currentStep = step;
    progress.percent = failed ? progress.percent : percent;
    if (!failed) {
        progress.downloaded = downloaded;
        progress.total = total;
        progress.speed = speed;
    }
    for (int i = 0; i < UpdateProgress::stepCount; ++i) {
        if (i < step)
            progress.steps[i] = UpdateProgress::Done;
        else if (i == step)
            progress.steps[i] = failed ? UpdateProgress::Error : UpdateProgress::Active;
        else
            progress.steps[i] = UpdateProgress::Pending;
    }

    wstring wideDetail = utf8ToWide(detail);
    if (failed) {
        progress.headline = i18n::tr(L"更新失败");
        progress.detail = wideDetail.empty() ? wstring(i18n::tr(L"更新过程中发生错误，请重试或手动下载。")) : wideDetail;
        progress.stepDetails[step] = progress.detail;
        return true;
    }

    wstring verTag = progress.target ? L" v" + formatVersion(*progress.target) : L"";
    progress.headline = i18n::fmt(L"正在更新至 PrismDock{0}（第 {1} / {2} 步）",
                                  {verTag, std::to_wstring(step + 1), std::to_wstring(UpdateProgress::stepCount)});

    if (step > 0)
        progress.stepDetails[0] = i18n::tr(L"已获取 SHA-256 校验值");
    if (step > 1) {
        progress.stepDetails[1] =
            progress.downloaded > 0 ? i18n::fmt(L"已下载 {0}", {formatBytes(progress.downloaded)}) : wstring(i18n::tr(L"下载完成"));
    }
    if (step > 2)
        progress.stepDetails[2] = i18n::tr(L"SHA-256 校验通过");
    if (step > 3)
        progress.stepDetails[3] = i18n::fmt(L"已核验程序版本{0}", {verTag});

    if (step == 1 && (downloaded > 0 || total > 0)) {
        wstring transfer = i18n::fmt(L"已下载 {0}", {formatBytes(downloaded)});
        if (total > 0)
            transfer += L" / " + formatBytes(total);
        if (speed > 0)
            transfer += L"  ·  " + formatBytes(speed) + L"/s";
        progress.detail = transfer;
        progress.stepDetails[1] = transfer;
    } else {
        progress.detail = wideDetail;
        if (!wideDetail.empty())
            progress.stepDetails[step] = wideDetail;
    }
    return true;
}

bool readUpdateProgress(const wstring& path, UpdateProgress& progress) {
    if (path.empty())
        return false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    std::string content;
    char buf[1024]{};
    DWORD got = 0;
    while (ReadFile(file, buf, sizeof buf, &got, nullptr) && got > 0) {
        content.append(buf, got);
        if (content.size() > 16384)
            break;
    }
    CloseHandle(file);
    return parseUpdateProgress(content, progress);
}

UpdateInstall::~UpdateInstall() {
    if (process) {
        CloseHandle(process);
        process = nullptr;
    }
}

bool UpdateInstall::exited() const {
    return !process || WaitForSingleObject(process, 0) == WAIT_OBJECT_0;
}

std::shared_ptr<UpdateInstall> UpdateInstall::start(HWND controller, HWND panelWindow, Version target) {
    wchar_t system[MAX_PATH]{};
    wchar_t tempDir[MAX_PATH]{};
    if (!controller || !GetSystemDirectoryW(system, MAX_PATH) || !GetTempPathW(MAX_PATH, tempDir))
        return {};

    wstring statusPath = wstring(tempDir) + L"PrismDock-update-" + std::to_wstring(GetCurrentProcessId()) +
                         L"-" + std::to_wstring(GetTickCount64()) + L".status";

    wstring exe = wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    // Windows PowerShell expects an encoded command in UTF-16LE.
    wstring script = L"$ownerPid=" + std::to_wstring(GetCurrentProcessId()) +
                     L"\n$controller=" + std::to_wstring(UINT_PTR(controller)) +
                     L"\n$panel=" + std::to_wstring(UINT_PTR(panelWindow)) +
                     L"\n$statusFile='" + escapePowerShellSingleQuoted(statusPath) +
                     L"'\n$version='" + formatVersion(target) + L"'\n" + installUpdateScript;
    auto bytes = reinterpret_cast<const BYTE*>(script.data());
    auto length = DWORD(script.size() * sizeof(wchar_t));
    constexpr DWORD base64 = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    DWORD count = 0;
    if (!CryptBinaryToStringW(bytes, length, base64, nullptr, &count))
        return {};
    wstring encoded(count, L'\0');
    if (!CryptBinaryToStringW(bytes, length, base64, encoded.data(), &count))
        return {};
    encoded.resize(count);

    wstring command = L"\"" + exe + L"\" -NoProfile -NonInteractive -EncodedCommand " + encoded;
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process))
        return {};
    CloseHandle(process.hThread);
    auto session = std::make_shared<UpdateInstall>();
    session->target = target;
    session->statusFile = std::move(statusPath);
    session->process = process.hProcess;
    return session;
}

std::shared_ptr<UpdateCheck> UpdateCheck::start(HWND window) {
    auto state = std::make_shared<UpdateCheck>();
    std::thread([state, window] {
        state->latest = fetch();
        state->running = false;
        PostMessageW(window, finished, WPARAM(state.get()), 0);
    }).detach();
    return state;
}
} // namespace settings
