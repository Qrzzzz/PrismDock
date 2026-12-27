#pragma once
#include "core/base.h"
#include <optional>

namespace settings {
using Version = std::array<int, 3>;
std::optional<Version> parseVersion(std::wstring_view text);
wstring formatVersion(Version v);
bool installUpdate(HWND controller, Version target);
inline constexpr wchar_t latestUrl[] = L"https://github.com/Qrzzzz/PrismDock/releases/latest";

struct UpdateCheck {
    static constexpr UINT finished = WM_APP + 61;
    std::optional<Version> latest;
    std::atomic<bool> running{true};
    static std::shared_ptr<UpdateCheck> start(HWND window);
};
} // namespace settings
