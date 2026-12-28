#pragma once
#include "catalog.h"
#include "dock/layout.h"
#include "panel.h"
#include <commdlg.h>
#include <knownfolders.h>
namespace settings {
inline wstring choose(HWND h, bool dir = false, bool icon = false) {
    ComPtr<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))))
        return {};
    DWORD flags;
    d->GetOptions(&flags);
    d->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_NODEREFERENCELINKS | (dir ? FOS_PICKFOLDERS : 0));
    COMDLG_FILTERSPEC filter{L"图标和程序", L"*.ico;*.exe;*.dll"};
    if (icon)
        d->SetFileTypes(1, &filter);
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(d->Show(h)) || FAILED(d->GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        return {};
    wstring result(path);
    CoTaskMemFree(path);
    return result;
}
struct Dialog {
    Config& cfg;
    vector<wstring> monitors{L"", L"*"};
    vector<int> savedControls;
    int fileLimit = 8;
    Pin pin;
    Catalog catalog;
    vector<Pin> selectedPins, draft;
    vector<wstring> excluded;
    Panel panel;
    int id{}, parentStyle = -1;
    bool layoutChanged = false;
    HWND window{};
    static constexpr UINT closed = WM_APP + 64, applied = WM_APP + 66;
    vector<int> controls(HWND h) const {
        vector<int> values{panel.appearance(), fileLimit};
        for (int k : {10, 12, 13, 14})
            values.push_back(int(SendDlgItemMessageW(h, k, CB_GETCURSEL, 0, 0)));
        for (int k : {11, 30, 31, 32, 34, 35, 36, 58, 59})
            values.push_back(IsDlgButtonChecked(h, k));
        for (int k = 20; k <= 28; ++k)
            values.push_back(int(SendDlgItemMessageW(h, k, TBM_GETPOS, 0, 0)));
        return values;
    }
    bool modified(HWND h) const {
        auto focus = GetFocus();
        int field = GetDlgCtrlID(focus);
        return (field >= 60 && field <= 69 && GetParent(focus) == h &&
                SendMessageW(focus, EM_GETMODIFY, 0, 0)) ||
               controls(h) != savedControls || draft != cfg.pins || excluded != cfg.excluded;
    }
    void finish(HWND h, int result) {
        if (window) {
            auto owner = GetWindow(h, GW_OWNER);
            DestroyWindow(h);
            window = nullptr;
            PostMessageW(owner, closed, result, 0);
        } else
            EndDialog(h, result);
    }
    bool show(HWND owner) {
        id = 101;
        window =
            CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner, proc, LPARAM(this));
        if (!window)
            return false;
        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_SHOWWINDOW);
        SetForegroundWindow(window);
        return true;
    }
    static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_INITDIALOG)
            SetWindowLongPtrW(h, DWLP_USER, l);
        auto self = (Dialog*)GetWindowLongPtrW(h, DWLP_USER);
        return self ? self->handle(h, m, w, l) : FALSE;
    }
    bool open(HWND owner, int id) {
        this->id = id;
        return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner, proc, LPARAM(this)) ==
               IDOK;
    }
    INT_PTR handle(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (id == 101) {
            if (m == WM_INITDIALOG)
                panel.create(h, cfg.appearance);
            if (m == WM_CLOSE) {
                finish(h, IDCANCEL);
                return TRUE;
            }
        } else if (m == WM_INITDIALOG)
            panel.decorate(h, parentStyle < 0 ? cfg.appearance : parentStyle);
        bool switching =
            id == 101 && m == WM_COMMAND && HIWORD(w) == BN_CLICKED && panel.changingPage(LOWORD(w));
        if (!switching && panel.handle(m, w, l))
            return TRUE;
        auto send = [&](int k, UINT msg, WPARAM a = 0, LPARAM b = 0) {
            return SendDlgItemMessageW(h, k, msg, a, b);
        };
        auto selected = [&](int k) { return int(send(k, CB_GETCURSEL)); };
        using Field = int Config::*;
        static constexpr Field fields[] = {&Config::size,   &Config::gap,     &Config::radius,
                                           &Config::margin, &Config::opacity, &Config::bend,
                                           &Config::blur,   &Config::tint,    &Config::recent};
        static constexpr int lo[] = {24, 0, 0, 0, 25, 0, 0, 0, 0},
                             hi[] = {100, 32, 70, 150, 100, 42, 24, 95, 8};
        static constexpr int anchors[] = {50, 9, 24, 10, 96, 18, 4, 22, 3};
        auto readout = [&](int i) {
            int v = int(send(20 + i, TBM_GETPOS));
            auto text = std::to_wstring(v);
            if (i == 4 || i == 7)
                text += L"%";
            else if (i < 4)
                text += L" px";
            if (i == 0 && IsDlgButtonChecked(h, 35))
                text = L"自动";
            SetDlgItemTextW(h, 60 + i, text.c_str());
        };
        auto syncLimit = [&] {
            int total = int(send(28, TBM_GETPOS));
            EnableWindow(GetDlgItem(h, 29), total > 0);
            EnableWindow(GetDlgItem(h, 69), total > 0);
            send(29, TBM_SETRANGEMAX, FALSE, std::max(1, total));
            send(29, TBM_SETPOS, TRUE, std::min(fileLimit, total));
            SetDlgItemTextW(h, 69, total ? std::to_wstring(std::min(fileLimit, total)).c_str() : L"—");
        };
        auto sliders = [&](bool reset) {
            fileLimit = reset ? 8 : cfg.recentFiles;
            CheckDlgButton(h, 35, reset || cfg.adaptive);
            for (int i = 0; i < 9; i++) {
                send(20 + i, TBM_SETRANGE, TRUE, MAKELONG(lo[i], hi[i]));
                send(20 + i, TBM_CLEARTICS, FALSE);
                send(20 + i, TBM_SETTIC, 0, anchors[i]);
                send(20 + i, TBM_SETPOS, TRUE, reset ? anchors[i] : cfg.*fields[i]);
                readout(i);
            }
            syncLimit();
        };
        if (m == WM_COMMAND && LOWORD(w) >= 60 && LOWORD(w) <= 69 && HIWORD(w) == EN_KILLFOCUS) {
            int i = LOWORD(w) - 60;
            BOOL valid{};
            int value = int(GetDlgItemInt(h, 60 + i, &valid, FALSE));
            if (valid && send(60 + i, EM_GETMODIFY)) {
                send(20 + i, TBM_SETPOS, TRUE, value);
                SendMessageW(h, WM_HSCROLL, TB_THUMBPOSITION, LPARAM(GetDlgItem(h, 20 + i)));
            } else if (i == 9)
                syncLimit();
            else
                readout(i);
            return TRUE;
        }
        if (m == WM_HSCROLL && l) {
            int i = GetDlgCtrlID(HWND(l)) - 20;
            if (i == 9) {
                fileLimit = int(send(29, TBM_GETPOS));
                if (fileLimit == send(28, TBM_GETPOS))
                    fileLimit = 8;
                syncLimit();
                return TRUE;
            }
            if (i == 8)
                syncLimit();
            if (i < 0 || i > 8)
                return FALSE;
            if (i == 0 && LOWORD(w) != TB_ENDTRACK && IsDlgButtonChecked(h, 35))
                CheckDlgButton(h, 35, BST_UNCHECKED);
            InvalidateRect(HWND(l), nullptr, FALSE);
            readout(i);
            return TRUE;
        }
        if (m == WM_CTLCOLORLISTBOX || m == WM_CTLCOLOREDIT || m == WM_CTLCOLORSTATIC ||
            m == WM_CTLCOLORBTN) {
            auto& c = panel.theme();
            auto color = m == WM_CTLCOLOREDIT ? c.control : c.paper;
            SetTextColor(HDC(w), c.text);
            SetBkColor(HDC(w), color);
            SetDCBrushColor(HDC(w), color);
            return INT_PTR(GetStockObject(DC_BRUSH));
        }
        if (id == 103 && m == Catalog::loaded) {
            catalog.complete(h, w);
            return TRUE;
        }
        if (id == 103 && m == WM_TIMER && w == Catalog::loadIcons) {
            catalog.visible(h);
            return TRUE;
        }
        if (m == WM_DRAWITEM && w == 50) {
            catalog.draw(*reinterpret_cast<DRAWITEMSTRUCT*>(l), panel.theme());
            return TRUE;
        }
        auto loadControls = [&] {
            auto combo = [&](int k, int i, const vector<wstring>& options) {
                send(k, CB_RESETCONTENT);
                for (auto& v : options)
                    send(k, CB_ADDSTRING, 0, LPARAM(v.c_str()));
                send(k, CB_SETCURSEL, i);
            };
            combo(10, int(cfg.mode), {L"仅在桌面显示", L"智能隐藏", L"始终显示"});
            combo(13, cfg.side, {L"底部", L"顶部", L"左侧", L"右侧"});
            combo(14, cfg.theme, {L"跟随系统", L"浅色", L"深色"});
            combo(15, cfg.appearance >= 4 ? 0 : 1 + (cfg.appearance & 1), {L"跟随系统", L"浅色", L"深色"});
            CheckDlgButton(h, 16, (cfg.appearance & 2) != 0);
            auto list = monitors;
            list[0] = L"主显示器";
            list[1] = L"全部显示器";
            int monitor = 0;
            for (int i = 1; i < int(monitors.size()); i++)
                if (monitors[i] == cfg.monitor)
                    monitor = i;
            if (!monitor && !cfg.monitor.empty()) {
                monitor = int(monitors.size());
                list.push_back(cfg.monitor.substr(0, CCHDEVICENAME) + L"（未连接）");
            }
            combo(12, monitor, list);
            draft = cfg.pins;
            excluded = cfg.excluded;
            panel.setPins(draft.size());
            sliders(false);
            CheckDlgButton(h, 34, cfg.names);
            CheckDlgButton(h, 59, cfg.genie);
            CheckDlgButton(h, 58, cfg.trashHint);
            CheckDlgButton(h, 36, integration::desktopBinHidden());
            CheckDlgButton(h, 11, cfg.edge);
            EnableWindow(GetDlgItem(h, 11), cfg.mode == Mode::Intelligent);
            CheckDlgButton(h, 30, cfg.motion);
            CheckDlgButton(h, 31, cfg.eco);
            CheckDlgButton(h, 32, startup());
            savedControls = controls(h);
        };
        auto saveControls = [&] {
            bool hide = IsDlgButtonChecked(h, 36), oldHide = integration::desktopBinHidden();
            if (hide && !integration::ensureBin(draft)) {
                MessageBoxW(h, L"固定项已满。请先取消固定一个项目，再隐藏桌面回收站。", L"设置未保存",
                            MB_ICONWARNING);
                return false;
            }
            panel.setPins(draft.size());
            int display = selected(12);
            const auto& monitor = display == int(monitors.size()) ? cfg.monitor : monitors.at(display);
            layoutChanged = cfg.mode != Mode(selected(10)) || cfg.edge != bool(IsDlgButtonChecked(h, 11)) ||
                            cfg.side != selected(13) || cfg.monitor != monitor ||
                            cfg.adaptive != bool(IsDlgButtonChecked(h, 35)) ||
                            cfg.eco != bool(IsDlgButtonChecked(h, 31)) || cfg.excluded != excluded ||
                            cfg.recentFiles != fileLimit || draft != cfg.pins;
            for (int i : {0, 1, 3, 6, 8})
                layoutChanged |= cfg.*fields[i] != int(send(20 + i, TBM_GETPOS));
            Config next = cfg;
            for (int i = 0; i < 9; i++)
                next.*fields[i] = int(send(20 + i, TBM_GETPOS));
            next.recentFiles = fileLimit;
            next.names = IsDlgButtonChecked(h, 34);
            next.genie = IsDlgButtonChecked(h, 59);
            next.trashHint = IsDlgButtonChecked(h, 58);
            next.adaptive = IsDlgButtonChecked(h, 35);
            next.pins = draft;
            next.excluded = excluded;
            next.mode = Mode(selected(10));
            next.monitor = monitor;
            next.side = selected(13);
            next.theme = selected(14);
            next.appearance = panel.appearance();
            next.edge = IsDlgButtonChecked(h, 11);
            next.motion = IsDlgButtonChecked(h, 30);
            next.eco = IsDlgButtonChecked(h, 31);
            if ((next.size != cfg.size || next.gap != cfg.gap || next.side != cfg.side ||
                 next.adaptive != cfg.adaptive || next.monitor != cfg.monitor || next.recent != cfg.recent ||
                 next.pins.size() > cfg.pins.size()) &&
                !Layout::confirm(h, next))
                return false;
            if (!next.save()) {
                MessageBoxW(h, L"无法写入 PrismDock.ini。请检查文件夹的写入权限，再次点击保存。",
                            L"设置未保存", MB_ICONWARNING);
                return false;
            }
            bool enable = IsDlgButtonChecked(h, 32);
            if (hide != oldHide && !integration::setDesktopBinHidden(hide)) {
                cfg.save();
                panel.note(L"无法更改桌面回收站");
                return false;
            }
            if (enable != startup() && !startup(true, enable)) {
                if (hide != oldHide)
                    integration::setDesktopBinHidden(oldHide);
                cfg.save();
                panel.note(L"无法更改开机启动设置");
                return false;
            }
            cfg = std::move(next);
            savedControls = controls(h);
            return true;
        };
        if (switching) {
            if (modified(h)) {
                int choice =
                    MessageBoxW(h, L"切换前保存更改吗？\n选择“否”会放弃本次修改，选择“取消”留在当前页。",
                                L"有尚未保存的设置", MB_YESNOCANCEL | MB_ICONQUESTION);
                if (choice == IDYES) {
                    if (!saveControls())
                        return TRUE;
                    if (auto owner = GetWindow(h, GW_OWNER))
                        SendMessageW(owner, applied, layoutChanged, 0);
                } else if (choice == IDNO) {
                    panel.applyStyle(savedControls.front());
                    loadControls();
                } else
                    return TRUE;
                panel.note(L"");
            }
            return panel.handle(m, w, l);
        }
        if (m == WM_INITDIALOG) {
            if (GetDlgItem(h, 55)) {
                send(55, LB_SETHORIZONTALEXTENT, 4000);
                for (auto& path : excluded)
                    send(55, LB_ADDSTRING, 0, LPARAM(path.c_str()));
            } else if (GetDlgItem(h, 50)) {
                catalog.init(h, cfg.pins);
            } else if (GetDlgItem(h, 40)) {
                SetDlgItemTextW(h, 40, pin.name.c_str());
                SetDlgItemTextW(h, 41, pin.icon.c_str());
            } else {
                loadControls();
            }
            return TRUE;
        }
        if (m != WM_COMMAND)
            return FALSE;
        int k = LOWORD(w);
        if (k == 51 && HIWORD(w) == EN_CHANGE && catalog.list)
            catalog.filter(h);
        if (k == 52)
            catalog.filter(h);
        if (k == 50 && HIWORD(w) == LBN_SELCHANGE)
            catalog.sync(h);
        if (k == 35)
            readout(0);
        if (k == 39) {
            sliders(true);
            for (int id : {10, 12, 13, 14})
                send(id, CB_SETCURSEL, 0);
            for (int id : {11, 30, 34, 58})
                CheckDlgButton(h, id, TRUE);
            CheckDlgButton(h, 31, FALSE);
        }
        if (k == 54) {
            Dialog editor{cfg};
            editor.parentStyle = panel.appearance();
            editor.excluded = excluded;
            if (editor.open(h, 104))
                excluded = std::move(editor.excluded);
        }
        if (k == 56) {
            auto path = choose(h);
            if (!path.empty()) {
                auto icon = integration::load(Pin{path});
                path = icon->target;
                if (std::none_of(excluded.begin(), excluded.end(),
                                 [&](auto& p) { return !_wcsicmp(p.c_str(), path.c_str()); })) {
                    excluded.push_back(path);
                    send(55, LB_ADDSTRING, 0, LPARAM(path.c_str()));
                }
            }
        }
        if (k == 57) {
            int i = int(send(55, LB_GETCURSEL));
            if (i >= 0) {
                excluded.erase(excluded.begin() + i);
                send(55, LB_DELETESTRING, i);
            }
        }
        if (k == IDOK && GetDlgItem(h, 55)) {
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (k == 37) {
            Config preview = cfg;
            preview.pins = draft;
            Dialog picker{preview};
            picker.parentStyle = panel.appearance();
            if (picker.open(h, 103)) {
                draft = std::move(picker.selectedPins);
                auto count = L"保存后固定 " + std::to_wstring(draft.size()) + L" 项";
                panel.setPins(draft.size());
                panel.note(count);
            }
        }
        if (k == 38) {
            Config defaults;
            defaults.resetPins();
            draft = defaults.pins;
            panel.setPins(draft.size());
            panel.note(L"保存后恢复默认固定项");
        }
        if (k == 10 || k == 39) {
            EnableWindow(GetDlgItem(h, 11), selected(10) == 1);
            InvalidateRect(GetDlgItem(h, 110), nullptr, FALSE);
        }
        if (k == 42) {
            auto s = choose(h, false, true);
            if (!s.empty())
                SetDlgItemTextW(h, 41, s.c_str());
        }
        if (k == 43) {
            SetDlgItemTextW(h, 40, L"");
            SetDlgItemTextW(h, 41, L"");
        }
        if (k == IDCANCEL)
            finish(h, k);
        if (k == IDOK) {
            if (GetDlgItem(h, 50)) {
                if (catalog.task && catalog.task->indices.empty())
                    return TRUE;
                catalog.sync(h);
                for (auto& e : catalog.entries)
                    if (e.checked)
                        selectedPins.push_back(e.pin);
                if (selectedPins.empty() || selectedPins.size() > 256)
                    return TRUE;
            } else if (GetDlgItem(h, 40)) {
                wchar_t text[4096]{};
                GetDlgItemTextW(h, 40, text, 4096);
                pin.name = text;
                GetDlgItemTextW(h, 41, text, 4096);
                pin.icon = text;
            } else {
                if (!saveControls())
                    return TRUE;
            }
            finish(h, IDOK);
        }
        return TRUE;
    }
};
} // namespace settings
