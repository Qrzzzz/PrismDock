#pragma once
#include "core/base.h"
#include <cstdint>
#include <optional>
#include <string_view>

namespace settings {
using Version = std::array<int, 3>;
std::optional<Version> parseVersion(std::wstring_view text);
wstring formatVersion(Version v);
wstring formatBytes(uint64_t bytes);
inline constexpr wchar_t latestUrl[] = L"https://github.com/Qrzzzz/PrismDock/releases/latest";

struct UpdateProgress {
    enum Phase {
        Idle,
        Checking,
        Available,
        UpToDate,
        Ahead,
        CheckFailed,
        Running,
        Failed,
    };
    enum StepState { Pending, Active, Done, Error };
    static constexpr int stepCount = 5;

    Phase phase = Idle;
    std::optional<Version> target;
    int currentStep = -1;
    std::array<StepState, stepCount> steps{Pending, Pending, Pending, Pending, Pending};
    int percent = -1;
    uint64_t downloaded = 0;
    uint64_t total = 0;
    uint64_t speed = 0;
    wstring headline;
    wstring detail;
    std::array<wstring, stepCount> stepDetails{};
};

bool parseUpdateProgress(std::string_view text, UpdateProgress& progress);
bool readUpdateProgress(const wstring& path, UpdateProgress& progress);

struct UpdateInstall {
    static constexpr UINT progressMsg = WM_APP + 62;
    Version target{};
    wstring statusFile;
    HANDLE process{};
    ~UpdateInstall();
    bool exited() const;
    static std::shared_ptr<UpdateInstall> start(HWND controller, HWND panelWindow, Version target);
};

struct UpdateCheck {
    static constexpr UINT finished = WM_APP + 61;
    std::optional<Version> latest;
    std::atomic<bool> running{true};
    static std::shared_ptr<UpdateCheck> start(HWND window);
};
} // namespace settings
