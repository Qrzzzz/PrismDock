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
    void init(HWND h, const vector<Pin>& pins) {
        list = GetDlgItem(h, 50);
        SendDlgItemMessageW(h, 51, EM_SETCUEBANNER, FALSE, LPARAM(L"应用名称或 Steam"));
        SendMessageW(list, LB_SETITEMHEIGHT, 0, MulDiv(48, GetDpiForWindow(h), 96));
        // Allow immediate selection while the Shell resolves the full list and display names.
        for (auto& pin : pins) {
            auto label = pin.name.empty() ? fs::path(pin.path).filename().wstring() : pin.name;
            entries.push_back({pin, false, true, true, label.empty() ? pin.path : label});
        }
        start(h, {});
        filter(h);
    }
    static constexpr UINT loaded = WM_APP + 65;
    static constexpr UINT loadIcons = 82;
    struct Work {
        vector<Entry> rows;
        vector<size_t> indices;
        std::atomic<bool> done{};
    };
    std::shared_ptr<Work> task;
    void start(HWND h, vector<size_t> indices) {
        task = std::make_shared<Work>();
        if (indices.empty())
            task->rows = entries;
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
        int end = std::min(count, first + int(r.bottom / SendMessageW(list, LB_GETITEMHEIGHT, 0, 0)) + 2);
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
            for (size_t i = 0; i < entries.size(); ++i)
                job->rows[i].checked = entries[i].checked;
            entries = std::move(job->rows);
            filter(h);
        } else {
            for (size_t i = 0; i < job->indices.size(); i++)
                entries[job->indices[i]].icon = std::move(job->rows[i].icon);
            InvalidateRect(list, nullptr, FALSE);
        }
        visible(h);
    }
    Entry& row(int i) { return entries[SendMessageW(list, LB_GETITEMDATA, i, 0)]; }
    void sync(HWND h) {
        int n = int(SendMessageW(list, LB_GETCOUNT, 0, 0));
        for (int i = 0; i < n; i++)
            row(i).checked = SendMessageW(list, LB_GETSEL, i, 0) > 0;
        auto count = std::count_if(entries.begin(), entries.end(), [](auto& e) { return e.checked; });
        wstring label = task && task->indices.empty() ? L"正在读取应用…"
                        : n == 0 && !count            ? L"没有匹配的应用"
                                                      : L"已选 " + std::to_wstring(count) + L" 项";
        if (count > 256)
            label = L"最多可固定 256 项";
        SetDlgItemTextW(h, 53, label.c_str());
        EnableWindow(GetDlgItem(h, IDOK), count > 0 && count <= 256 && !(task && task->indices.empty()));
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
                    text += L" 网页 " + e.pin.path;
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
    void draw(DRAWITEMSTRUCT& d, const Palette& colors) {
        if (d.itemID == UINT(-1))
            return;
        auto& e = row(d.itemID);
        if (!e.icon && !task)
            SetTimer(GetParent(list), loadIcons, 65, nullptr);
        auto r = d.rcItem;
        int unit = (r.bottom - r.top) / 4;
        bool on = d.itemState & ODS_SELECTED;
        HDC dc{};
        auto buffer = BeginBufferedPaint(d.hDC, &r, BPBF_TOPDOWNDIB, nullptr, &dc);
        if (!buffer)
            dc = d.hDC;
        auto solid = colors;
        solid.acrylic = false;
        Paint p{dc, nullptr, solid, r};
        if (buffer)
            GetBufferedPaintBits(buffer, &p.bits, &p.pitch);
        p.fill(r, colors.paper);
        if (on) {
            auto mark = r;
            InflateRect(&mark, -unit / 3, -unit / 6);
            p.fill(mark, surface::mix(colors.paper, colors.accent, colors.dark ? .12f : .08f), unit / 2);
        }
        int side = unit * 5 / 2;
        if (e.icon && e.icon->image)
            DrawIconEx(dc, r.left + unit, r.top + (r.bottom - r.top - side) / 2, e.icon->image, side, side, 0,
                       nullptr, DI_NORMAL);
        RECT check{r.right - 3 * unit, r.top + unit, r.right - unit, r.top + 3 * unit};
        InflateRect(&check, -unit / 5, -unit / 5);
        p.fill(check, on ? colors.accent : colors.muted, unit / 3);
        if (on) {
            auto pen = CreatePen(PS_SOLID, std::max(1, unit / 6), colors.onAccent);
            auto old = SelectObject(dc, pen);
            MoveToEx(dc, check.left + unit / 3, check.top + unit * 4 / 5, nullptr);
            LineTo(dc, check.left + unit * 2 / 3, check.bottom - unit / 2);
            LineTo(dc, check.right - unit / 4, check.top + unit / 2);
            SelectObject(dc, old);
            DeleteObject(pen);
        } else {
            InflateRect(&check, -1, -1);
            p.fill(check, colors.control, unit / 3 - 1);
        }
        r.left += 9 * unit / 2;
        r.right -= 4 * unit;
        auto font = (HFONT)SendMessageW(list, WM_GETFONT, 0, 0);
        bool steam = e.pin.path.starts_with(L"steam://");
        bool web = integration::isWeb(e.pin.path);
        if (e.pinned || steam || web) {
            auto tag = r;
            tag.left = tag.right - ((steam || web) && e.pinned ? 10 : 6) * unit;
            r.right = tag.left - unit / 2;
            auto caption = web     ? (e.pinned ? L"网页 · 已固定" : L"网页")
                           : steam ? (e.pinned ? L"Steam · 已固定" : L"Steam")
                                   : L"已固定";
            p.text(tag, caption, font, colors.muted, DT_RIGHT);
        }
        if (web) {
            auto detail = r;
            detail.top = r.bottom = (r.top + r.bottom) / 2;
            auto address = e.pin.path.substr(0, e.pin.path.find_first_of(L"?#"));
            p.text(detail, address.c_str(), font, colors.muted);
        }
        p.text(r, e.label.c_str(), font, colors.text);
        if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT))
            DrawFocusRect(dc, &d.rcItem);
        if (buffer) {
            BufferedPaintSetAlpha(buffer, nullptr, 255);
            EndBufferedPaint(buffer, TRUE);
        }
    }
};
} // namespace settings
