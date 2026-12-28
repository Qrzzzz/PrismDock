#pragma once
#include "shell/integration.h"

// Session-only MRU. Current task windows seed the list; foreground activations take precedence.
class Recent {
    struct Entry {
        Pin pin;
        bool file;
    };
    vector<Entry> history;
    static bool same(const Pin& a, const Pin& b) { return integration::samePath(a.path, b.path); }

  public:
    void remember(Pin p, bool file) {
        std::erase_if(history, [&](const Entry& other) { return same(other.pin, p); });
        history.insert(history.begin(), Entry{std::move(p), file});
        if (history.size() > 24)
            history.resize(24);
    }
    vector<Pin> collect(const Config& cfg, const vector<integration::Icon>& icons,
                        const vector<integration::Window>& windows, int limit) {
        auto out = cfg.pins;
        if (!cfg.recent)
            history.clear();
        if (!limit)
            return out;
        auto fg = GetForegroundWindow();
        vector<Entry> opened;
        for (auto& w : windows) {
            if (w.tray || w.exe.empty() || cfg.excludes(w.exe))
                continue;
            auto name = fs::path(w.exe).filename().wstring();
            if (name == L"SearchHost.exe" || name == L"ShellExperienceHost.exe" ||
                name == L"StartMenuExperienceHost.exe" || name == L"TextInputHost.exe" ||
                name == L"ScreenClippingHost.exe")
                continue;
            Pin entry{w.exe};
            bool folder = cls(w.h) == L"CabinetWClass";
            if (folder) {
                entry.path = w.folder;
                if (entry.path.empty())
                    continue;
            } else {
                if (!_wcsicmp(name.c_str(), L"explorer.exe"))
                    continue;
                bool pinned = false;
                for (size_t i = 0; i < cfg.pins.size(); i++) {
                    auto icon = i < icons.size() && icons[i] && icons[i]->path == cfg.pins[i].path ? icons[i]
                                                                                                   : nullptr;
                    if (integration::matches(w, cfg.pins[i], icon)) {
                        pinned = true;
                        break;
                    }
                }
                if (pinned)
                    continue;
                if (name == L"ApplicationFrameHost.exe") {
                    if (w.id.empty())
                        continue;
                    entry.path = apps + w.id;
                    wchar_t caption[160]{};
                    GetWindowTextW(w.h, caption, 160);
                    entry.name = caption;
                }
            }
            if (cfg.excludes(entry.path))
                continue;
            if (w.h == fg)
                remember(entry, folder);
            opened.push_back({std::move(entry), folder});
        }
        int files = 0;
        auto append = [&](const Entry& candidate) {
            if (candidate.file && files >= cfg.recentFiles)
                return;
            const auto& p = candidate.pin;
            if (cfg.excludes(p.path))
                return;
            if (int(out.size() - cfg.pins.size()) >= limit)
                return;
            if (std::any_of(out.begin(), out.end(), [&](auto& x) { return same(x, p); }))
                return;
            for (size_t i = 0; i < cfg.pins.size() && i < icons.size(); i++)
                if (icons[i] && icons[i]->path == cfg.pins[i].path &&
                    (integration::samePath(icons[i]->target, p.path) ||
                     integration::clientMatch(icons[i]->target, p.path)))
                    return;
            if (!p.path.starts_with(apps) &&
                std::none_of(opened.begin(), opened.end(), [&](auto& x) { return same(p, x.pin); }) &&
                GetFileAttributesW(p.path.c_str()) == INVALID_FILE_ATTRIBUTES)
                return;
            out.push_back(p);
            if (candidate.file)
                ++files;
        };
        for (auto& p : history)
            append(p);
        for (auto& p : opened)
            append(p);
        return out;
    }
};
