#include "update.h"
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

namespace {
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
