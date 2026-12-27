#pragma once
#include "catalog.h"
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
    wstring status;
    Pin pin;
    Catalog catalog;
    vector<Pin> selectedPins, draft;
    vector<wstring> excluded;
    Panel panel;
    int id{}, parentStyle = -1;
    bool layoutChanged = false;
    HWND window{};
    static constexpr UINT closed = WM_APP + 64;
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
    static bool desktopBin(bool write = false, bool hidden = false) {
        const auto key =
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel";
        const auto id = L"{645FF040-5081-101B-9F08-00AA002F954E}";
        DWORD value = hidden, size = sizeof value;
        if (!write)
            return RegGetValueW(HKEY_CURRENT_USER, key, id, RRF_RT_REG_DWORD, nullptr, &value, &size) ==
                       ERROR_SUCCESS &&
                   value;
        if (RegSetKeyValueW(HKEY_CURRENT_USER, key, id, REG_DWORD, &value, size) != ERROR_SUCCESS)
            return false;
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
        auto view = FindWindowExW(GetShellWindow(), nullptr, L"SHELLDLL_DefView", nullptr);
        if (!view) {
            HWND worker = nullptr;
            while (!view && (worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr)))
                view = FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
        }
        if (view)
            PostMessageW(view, WM_COMMAND, 0x7103, 0);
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
        if (panel.handle(m, w, l))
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
        auto sliders = [&](bool reset) {
            CheckDlgButton(h, 35, reset || cfg.adaptive);
            EnableWindow(GetDlgItem(h, 20), !IsDlgButtonChecked(h, 35));
            for (int i = 0; i < 9; i++) {
                send(20 + i, TBM_SETRANGE, TRUE, MAKELONG(lo[i], hi[i]));
                send(20 + i, TBM_CLEARTICS, FALSE);
                send(20 + i, TBM_SETTIC, 0, anchors[i]);
                send(20 + i, TBM_SETPOS, TRUE, reset ? anchors[i] : cfg.*fields[i]);
                readout(i);
            }
        };
        if (m == WM_HSCROLL && l) {
            int i = GetDlgCtrlID(HWND(l)) - 20;
            if (i < 0 || i > 8)
                return FALSE;
            if (LOWORD(w) == TB_THUMBPOSITION) {
                int v = int(send(20 + i, TBM_GETPOS));
                if (abs(v - anchors[i]) <= (hi[i] - lo[i]) / 30)
                    send(20 + i, TBM_SETPOS, TRUE, anchors[i]);
            }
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
        if (m == WM_INITDIALOG) {
            if (GetDlgItem(h, 55)) {
                send(55, LB_SETHORIZONTALEXTENT, 4000);
                for (auto& path : excluded)
                    send(55, LB_ADDSTRING, 0, LPARAM(path.c_str()));
            } else if (GetDlgItem(h, 50)) {
                catalog.init(h);
            } else if (GetDlgItem(h, 40)) {
                SetDlgItemTextW(h, 40, pin.name.c_str());
                SetDlgItemTextW(h, 41, pin.icon.c_str());
            } else {
                auto combo = [&](int k, int i, vector<wstring> options) {
                    for (auto& v : options)
                        send(k, CB_ADDSTRING, 0, LPARAM(v.c_str()));
                    send(k, CB_SETCURSEL, i);
                };
                combo(10, int(cfg.mode), {L"仅在桌面显示", L"智能隐藏", L"始终显示"});
                combo(13, cfg.side, {L"底部", L"顶部", L"左侧", L"右侧"});
                combo(14, cfg.theme, {L"跟随系统", L"浅色", L"深色"});
                auto list = monitors;
                list[0] = L"主显示器";
                list[1] = L"全部显示器";
                int monitor = 0;
                for (int i = 1; i < int(monitors.size()); i++)
                    if (monitors[i] == cfg.monitor)
                        monitor = i;
                combo(12, monitor, list);
                draft = cfg.pins;
                excluded = cfg.excluded;
                panel.setPins(draft.size());
                sliders(false);
                CheckDlgButton(h, 34, cfg.names);
                CheckDlgButton(h, 58, cfg.trashHint);
                CheckDlgButton(h, 36, desktopBin());
                CheckDlgButton(h, 11, cfg.edge);
                EnableWindow(GetDlgItem(h, 11), cfg.mode == Mode::Intelligent);
                CheckDlgButton(h, 30, cfg.motion);
                CheckDlgButton(h, 31, cfg.eco);
                CheckDlgButton(h, 32, startup());
                panel.note(status);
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
        if (k == 35) {
            EnableWindow(GetDlgItem(h, 20), !IsDlgButtonChecked(h, 35));
            readout(0);
        }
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
            Dialog picker{cfg};
            picker.parentStyle = panel.appearance();
            if (picker.open(h, 103)) {
                for (auto& p : picker.selectedPins)
                    if (draft.size() < 256 && std::none_of(draft.begin(), draft.end(), [&](auto& x) {
                            return !_wcsicmp(x.path.c_str(), p.path.c_str());
                        }))
                        draft.push_back(p);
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
        if (k == 10 || k == 39)
            EnableWindow(GetDlgItem(h, 11), selected(10) == 1);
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
                catalog.sync(h);
                for (auto& e : catalog.entries)
                    if (e.checked)
                        selectedPins.push_back(e.pin);
                if (selectedPins.empty())
                    return TRUE;
            } else if (GetDlgItem(h, 40)) {
                wchar_t text[4096]{};
                GetDlgItemTextW(h, 40, text, 4096);
                pin.name = text;
                GetDlgItemTextW(h, 41, text, 4096);
                pin.icon = text;
            } else {
                bool hide = IsDlgButtonChecked(h, 36);
                if (hide != desktopBin() && !desktopBin(true, hide)) {
                    panel.note(L"无法更改桌面回收站");
                    return TRUE;
                }
                bool enable = IsDlgButtonChecked(h, 32);
                if (enable != startup() && !startup(true, enable)) {
                    panel.note(L"无法更改开机启动设置");
                    return TRUE;
                }
                layoutChanged =
                    cfg.side != selected(13) || cfg.monitor != monitors.at(selected(12)) ||
                    cfg.adaptive != bool(IsDlgButtonChecked(h, 35)) ||
                    cfg.eco != bool(IsDlgButtonChecked(h, 31)) || cfg.excluded != excluded ||
                    !std::equal(draft.begin(), draft.end(), cfg.pins.begin(), cfg.pins.end(),
                                [](auto& a, auto& b) {
                                    return a.path == b.path && a.icon == b.icon && a.name == b.name;
                                });
                for (int i : {0, 1, 3, 6, 8})
                    layoutChanged |= cfg.*fields[i] != int(send(20 + i, TBM_GETPOS));
                for (int i = 0; i < 9; i++)
                    cfg.*fields[i] = int(send(20 + i, TBM_GETPOS));
                cfg.names = IsDlgButtonChecked(h, 34);
                cfg.trashHint = IsDlgButtonChecked(h, 58);
                cfg.adaptive = IsDlgButtonChecked(h, 35);
                cfg.pins = std::move(draft);
                cfg.excluded = std::move(excluded);
                cfg.mode = Mode(selected(10));
                cfg.monitor = monitors.at(selected(12));
                cfg.side = selected(13);
                cfg.theme = selected(14);
                cfg.appearance = panel.appearance();
                cfg.edge = IsDlgButtonChecked(h, 11);
                cfg.motion = IsDlgButtonChecked(h, 30);
                cfg.eco = IsDlgButtonChecked(h, 31);
            }
            finish(h, IDOK);
        }
        return TRUE;
    }
};
} // namespace settings
