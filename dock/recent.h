#pragma once
#include "shell/integration.h"

// Session-only MRU. Current task windows seed the list; foreground activations take precedence.
class Recent {
    vector<Pin> history;
    static bool same(const Pin& a, const Pin& b) { return !_wcsicmp(a.path.c_str(), b.path.c_str()); }

  public:
    void remember(Pin p) {
        std::erase_if(history, [&](const Pin& other) { return same(other, p); });
        history.insert(history.begin(), std::move(p));
        if (history.size() > 24)
            history.resize(24);
    }
    vector<Pin> collect(const Config& cfg, const vector<integration::Icon>& icons,
                        const vector<integration::Window>& windows) {
        auto out = cfg.pins;
        if (!cfg.recent) {
            history.clear();
            return out;
        }
        auto fg = GetForegroundWindow();
        vector<Pin> opened;
        for (auto& w : windows) {
            if (w.tray || w.exe.empty())
                continue;
            auto name = fs::path(w.exe).filename().wstring();
            if (name == L"SearchHost.exe" || name == L"ShellExperienceHost.exe" ||
                name == L"StartMenuExperienceHost.exe" || name == L"TextInputHost.exe" ||
                name == L"ScreenClippingHost.exe")
                continue;
            Pin entry{w.exe};
            entry.window = w.h;
            if (cls(w.h) == L"CabinetWClass") {
                entry.path = integration::explorerPath(w.h);
                if (entry.path.empty())
                    continue;
            } else {
                if (!_wcsicmp(name.c_str(), L"explorer.exe"))
                    continue;
                bool pinned = false;
                for (size_t i = 0; i < cfg.pins.size(); i++) {
                    if (integration::matches(w, cfg.pins[i], i < icons.size() ? icons[i] : nullptr)) {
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
                remember(entry);
            opened.push_back(entry);
        }
        auto append = [&](Pin p) {
            if (cfg.excludes(p.path))
                return;
            if (int(out.size() - cfg.pins.size()) >= cfg.recent)
                return;
            if (std::any_of(out.begin(), out.end(), [&](auto& x) { return same(x, p); }))
                return;
            for (size_t i = 0; i < cfg.pins.size() && i < icons.size(); i++)
                if (icons[i] && (!_wcsicmp(icons[i]->target.c_str(), p.path.c_str()) ||
                                 integration::clientMatch(icons[i]->target, p.path)))
                    return;
            auto it = std::find_if(opened.begin(), opened.end(), [&](auto& x) { return same(p, x); });
            p.window = it == opened.end() ? nullptr : it->window;
            if (!p.window && !p.path.starts_with(apps) &&
                GetFileAttributesW(p.path.c_str()) == INVALID_FILE_ATTRIBUTES)
                return;
            out.push_back(std::move(p));
        };
        for (auto& p : history)
            append(p);
        for (auto& p : opened)
            append(p);
        return out;
    }
};
