#include "settings/update.h"

int wmain() {
    using namespace settings;
    if (parseVersion(L"1.5.3") != Version{1, 5, 3} || parseVersion(L"1.5") || parseVersion(L"1.5.3.0"))
        return 1;
    if (formatVersion({1, 5, 3}) != L"1.5.3")
        return 2;
    if (formatBytes(512) != L"512 B" || formatBytes(1536) != L"1.5 KB" ||
        formatBytes(256ULL * 1024ULL) != L"256 KB" || formatBytes(3ULL * 1024ULL * 1024ULL) != L"3.0 MB")
        return 3;

    UpdateProgress p;
    p.target = Version{1, 5, 4};

    // Reject truncated snapshots missing end=1.
    if (parseUpdateProgress("step=1\nstate=running\npercent=40\n", p))
        return 4;

    // Parse active download progress with bytes and speed.
    if (!parseUpdateProgress(
            "step=1\nstate=running\npercent=50\ndownloaded=2097152\ntotal=4194304\nspeed=1048576\n"
            "detail=正在下载 PrismDock-1.5.4-win-x64.zip\nend=1\n",
            p))
        return 5;
    if (p.phase != UpdateProgress::Running || p.currentStep != 1 || p.percent != 50 ||
        p.steps[0] != UpdateProgress::Done || p.steps[1] != UpdateProgress::Active ||
        p.steps[2] != UpdateProgress::Pending || p.downloaded != 2097152 || p.total != 4194304 ||
        p.speed != 1048576 || p.detail.find(L"2.0 MB / 4.0 MB") == wstring::npos ||
        p.detail.find(L"1.0 MB/s") == wstring::npos)
        return 6;

    // Parse verification step after download completes.
    if (!parseUpdateProgress(
            "step=2\nstate=running\npercent=-1\ndownloaded=4194304\ntotal=4194304\nspeed=0\n"
            "detail=正在计算并核对安装包 SHA-256 校验值…\nend=1\n",
            p))
        return 7;
    if (p.steps[0] != UpdateProgress::Done || p.steps[1] != UpdateProgress::Done ||
        p.steps[2] != UpdateProgress::Active || p.percent != -1 ||
        p.stepDetails[1].find(L"4.0 MB") == wstring::npos)
        return 8;

    // Parse failure state and preserve failed step marker.
    if (!parseUpdateProgress(
            "step=2\nstate=error\npercent=-1\ndownloaded=0\ntotal=0\nspeed=0\n"
            "detail=发布包 SHA-256 校验失败。\nend=1\n",
            p))
        return 9;
    if (p.phase != UpdateProgress::Failed || p.steps[2] != UpdateProgress::Error ||
        p.detail != L"发布包 SHA-256 校验失败。")
        return 10;

    return 0;
}
