#pragma once
#include "shell/icon_batch.h"
#include "panel.h"
#include <commctrl.h>
namespace settings {
struct Catalog {
    struct Entry {
        Pin pin;
        bool extra = false, checked = false, pinned = false;
        wstring label;
        integration::Icon icon;
    };
    vector<Entry> entries;
    HWND list{};
    static bool auxiliary(wstring text) {
        CharLowerBuffW(text.data(), DWORD(text.size()));
        for (auto part : {L"卸载",
                          L"解除安装",
                          L"uninstall",
                          L"unins0",
                          L"readme",
                          L"帮助文档",
                          L"修复工具",
                          L"\\windows\\",
                          L"microsoft.windows.",
                          L"microsoft.windowsstore_",
                          L"windows.immersivecontrolpanel",
                          L"microsoft.sechealthui",
                          L"microsoft.gethelp_",
                          L"microsoft.yourphone_",
                          L"microsoft.zune",
                          L"microsoft.paint_",
                          L"microsoft.photos_",
                          L"microsoft.screensketch_",
                          L"microsoft.windows",
                          L"microsoft.todos_",
                          L"ms-resource:",
                          L"windows tools",
                          L"系统工具",
                          L"character map",
                          L"add to archive...",
                          L"\\system32\\",
                          L"windowsadministrativetools",
                          L"microsoft.windowsterminal_",
                          L"windows accessories"})
            if (text.find(part) != wstring::npos)
                return true;
        return false;
    }
    static wstring displayLabel(const Pin& pin) {
        auto label = pin.name.empty() ? (integration::isWeb(pin.path) ? integration::webHost(pin.path)
                                                                      : fs::path(pin.path).filename().wstring())
                                      : pin.name;
        if (auto pos = label.find(L'\n'); pos != wstring::npos)
            label.resize(pos);
        return label.empty() ? pin.path : label;
    }
    void init(HWND h, const vector<Pin>& pins, int rowHeight) {
        list = GetDlgItem(h, 50);
        SendDlgItemMessageW(h, 51, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"搜索应用、网页或 Steam…")));
        SendMessageW(list, LB_SETITEMHEIGHT, 0, rowHeight);
        // Allow immediate selection while the Shell resolves the full list and display names.
        for (auto& pin : pins)
            entries.push_back({pin, false, true, true, displayLabel(pin)});
        start(h, {});
        filter(h);
    }
    static constexpr UINT loaded = WM_APP + 65;
    static constexpr UINT loadIcons = 82;
    struct Work {
        vector<Entry> rows;
        vector<size_t> indices;
        size_t initialPins = 0;
        std::atomic<bool> done{};
    };
    std::shared_ptr<Work> task;
    void start(HWND h, vector<size_t> indices) {
        task = std::make_shared<Work>();
        if (indices.empty()) {
            task->rows = entries;
            task->initialPins = entries.size();
        }
        for (auto i : indices)
            task->rows.push_back(entries[i]);
        task->indices = std::move(indices);
        std::thread([job = task, h] {
            auto com = OleInitialize(nullptr);
            integration::IconBatch batch;
            auto& rows = job->rows;
            if (job->indices.empty()) {
                auto pinned = rows.size();
                std::set<integration::PinKey> seen;
                for (auto& row : rows)
                    seen.insert(integration::pinKey(row.pin));
                auto append = [&](Pin p) {
                    if (!seen.insert(integration::pinKey(p)).second)
                        return;
                    bool extra = auxiliary(p.name + L" " + p.path);
                    rows.push_back({std::move(p), extra});
                };
                for (auto& p : batch.applications())
                    append(std::move(p));
                for (auto& p : integration::steamApps())
                    append(std::move(p));
                for (auto& row : rows) {
                    row.label = row.pin.name.empty() ? integration::title(row.pin) : row.pin.name;
                    if (auto pos = row.label.find(L'\n'); pos != wstring::npos)
                        row.label.resize(pos);
                }
                std::sort(rows.begin() + pinned, rows.end(), [](auto& a, auto& b) {
                    int order = lstrcmpiW(a.pin.name.c_str(), b.pin.name.c_str());
                    return order ? order < 0 : a.extra < b.extra;
                });
                for (size_t i = pinned + 1; i < rows.size(); ++i)
                    if (!lstrcmpiW(rows[i - 1].pin.name.c_str(), rows[i].pin.name.c_str()))
                        rows[i].extra = true;
            } else
                for (auto& e : rows) {
                    if (job.use_count() == 1)
                        break;
                    if (e.pin.path.starts_with(apps))
                        e.icon = batch.resolve(e.pin);
                    if (!e.icon)
                        e.icon = integration::load(e.pin);
                }
            if (SUCCEEDED(com))
                OleUninitialize();
            job->done = true;
            PostMessageW(h, loaded, WPARAM(job.get()), 0);
        }).detach();
    }
    void visible(HWND h) {
        KillTimer(h, loadIcons);
        if (task)
            return;
        RECT r{};
        GetClientRect(list, &r);
        int first = int(SendMessageW(list, LB_GETTOPINDEX, 0, 0));
        int count = int(SendMessageW(list, LB_GETCOUNT, 0, 0));
        int rowH = std::max(1, int(SendMessageW(list, LB_GETITEMHEIGHT, 0, 0)));
        int end = std::min(count, first + int(r.bottom / rowH) + 2);
        vector<size_t> indices;
        for (int i = first; i < end; i++)
            if (!row(i).icon)
                indices.push_back(size_t(&row(i) - entries.data()));
        if (!indices.empty())
            start(h, std::move(indices));
    }
    void complete(HWND h, WPARAM token) {
        if (!task || WPARAM(task.get()) != token || !task->done)
            return;
        auto job = std::move(task);
        if (job->indices.empty()) {
            std::set<integration::PinKey> seen;
            for (auto& entry : entries)
                seen.insert(integration::pinKey(entry.pin));
            for (size_t i = job->initialPins; i < job->rows.size(); ++i)
                if (seen.insert(integration::pinKey(job->rows[i].pin)).second)
                    entries.push_back(std::move(job->rows[i]));
            filter(h);
        } else {
            for (size_t i = 0; i < job->indices.size(); i++)
                if (job->indices[i] < entries.size() && entries[job->indices[i]].pin == job->rows[i].pin)
                    entries[job->indices[i]].icon = std::move(job->rows[i].icon);
            InvalidateRect(list, nullptr, FALSE);
        }
        visible(h);
    }
    Entry& row(int i) { return entries[SendMessageW(list, LB_GETITEMDATA, i, 0)]; }
    void addPin(HWND h, Pin pin) {
        sync(h);
        auto key = integration::pinKey(pin);
        for (auto& e : entries) {
            if (integration::pinKey(e.pin) == key) {
                e.pin = std::move(pin);
                e.checked = true;
                e.pinned = true;
                e.label = displayLabel(e.pin);
                e.icon.reset();
                filter(h);
                visible(h);
                return;
            }
        }
        Entry added{std::move(pin), false, true, true};
        added.label = displayLabel(added.pin);
        entries.insert(entries.begin(), std::move(added));
        filter(h);
        visible(h);
    }
    void updateRow(HWND h, int listIndex, Pin updated) {
        if (listIndex < 0 || listIndex >= int(SendMessageW(list, LB_GETCOUNT, 0, 0)))
            return;
        auto& e = row(listIndex);
        auto oldKey = integration::pinKey(e.pin);
        auto newKey = integration::pinKey(updated);
        e.pin = std::move(updated);
        e.label = e.pin.name.empty() ? integration::title(e.pin) : e.pin.name;
        if (auto pos = e.label.find(L'\n'); pos != wstring::npos)
            e.label.resize(pos);
        if (e.label.empty())
            e.label = displayLabel(e.pin);
        e.icon.reset();
        if (oldKey != newKey) {
            auto duplicate = std::find_if(entries.begin(), entries.end(), [&](auto& other) {
                return &other != &e && !other.checked && integration::pinKey(other.pin) == newKey;
            });
            if (duplicate != entries.end()) {
                if (task && !task->indices.empty())
                    task.reset();
                entries.erase(duplicate);
            }
            filter(h);
            visible(h);
            return;
        }
        RECT r{};
        if (SendMessageW(list, LB_GETITEMRECT, listIndex, LPARAM(&r)) != LB_ERR)
            InvalidateRect(list, &r, FALSE);
        visible(h);
    }
    void sync(HWND h) {
        int n = int(SendMessageW(list, LB_GETCOUNT, 0, 0));
        for (int i = 0; i < n; i++)
            row(i).checked = SendMessageW(list, LB_GETSEL, i, 0) > 0;
        auto count = std::count_if(entries.begin(), entries.end(), [](auto& e) { return e.checked; });
        wstring label = task && task->indices.empty() ? wstring(i18n::tr(L"正在读取应用…"))
                        : n == 0 && !count            ? wstring(i18n::tr(L"没有匹配的应用"))
                                                      : i18n::fmt(L"已选 {0} 项", {std::to_wstring(count)});
        if (count > 256)
            label = i18n::tr(L"最多可固定 256 项");
        SetDlgItemTextW(h, 53, label.c_str());
        bool loading = task && task->indices.empty();
        EnableWindow(GetDlgItem(h, IDOK), count > 0 && count <= 256 && !loading);
        if (auto addWeb = GetDlgItem(h, 58))
            EnableWindow(addWeb, !loading);
    }
    void filter(HWND h) {
        wchar_t q[256]{};
        GetDlgItemTextW(h, 51, q, 256);
        bool all = IsDlgButtonChecked(h, 52);
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < entries.size(); i++) {
            auto& e = entries[i];
            if (!all && e.extra && !*q && !e.checked)
                continue;
            if (*q) {
                auto text = e.pin.path.starts_with(L"steam://") ? e.label + L" Steam" : e.label;
                if (integration::isWeb(e.pin.path))
                    text += L" " + wstring(i18n::tr(L"网页")) + L" " + e.pin.path;
                if (FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | NORM_IGNORECASE, text.c_str(),
                                    -1, q, -1, nullptr, nullptr, nullptr, 0) < 0)
                    continue;
            }
            auto index = SendMessageW(list, LB_ADDSTRING, 0, LPARAM(e.label.c_str()));
            SendMessageW(list, LB_SETITEMDATA, index, i);
            if (e.checked)
                SendMessageW(list, LB_SETSEL, TRUE, index);
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
        sync(h);
    }
    void draw(DRAWITEMSTRUCT& d, const Panel& panel) {
        if (d.itemID == UINT(-1))
            return;
        auto& e = row(d.itemID);
        if (!e.icon && !task)
            SetTimer(GetParent(list), loadIcons, 65, nullptr);
        bool on = (d.itemState & ODS_SELECTED) != 0;
        bool steam = e.pin.path.starts_with(L"steam://");
        bool web = integration::isWeb(e.pin.path);
        wstring badge = web     ? wstring(e.pinned ? i18n::tr(L"网页 · 已固定") : i18n::tr(L"网页"))
                        : steam ? wstring(e.pinned ? i18n::tr(L"Steam · 已固定") : L"Steam")
                        : e.pinned ? wstring(i18n::tr(L"已固定"))
                                   : wstring();
        wstring subtitle;
        if (web)
            subtitle = e.pin.path.substr(0, e.pin.path.find_first_of(L"?#"));
        else if (steam)
            subtitle = i18n::tr(L"Steam 游戏");
        else if (!e.pin.path.starts_with(apps) && e.pin.path != bin)
            subtitle = e.pin.path;
        panel.drawListRow(d, e.icon ? e.icon->image : nullptr, e.label, subtitle, badge, on, true, on);
    }
};
} // namespace settings
