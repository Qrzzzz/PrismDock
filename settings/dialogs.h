#pragma once
#include "core/config.h"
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
    vector<Pin> catalog;
    static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_INITDIALOG)
            SetWindowLongPtrW(h, DWLP_USER, l);
        auto self = (Dialog*)GetWindowLongPtrW(h, DWLP_USER);
        return self ? self->handle(h, m, w) : FALSE;
    }
    bool open(HWND owner, int id) {
        return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner, proc, LPARAM(this)) ==
               IDOK;
    }
    INT_PTR handle(HWND h, UINT m, WPARAM w) {
        auto send = [&](int k, UINT msg, WPARAM a = 0, LPARAM b = 0) {
            return SendDlgItemMessageW(h, k, msg, a, b);
        };
        auto selected = [&](int k) { return int(send(k, CB_GETCURSEL)); };
        int* vals[] = {&cfg.size,    &cfg.gap,  &cfg.radius, &cfg.margin,
                       &cfg.opacity, &cfg.bend, &cfg.blur,   &cfg.tint};
        if (m == WM_INITDIALOG) {
            if (GetDlgItem(h, 50)) {
                ComPtr<IShellItem> root;
                ComPtr<IEnumShellItems> it;
                if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
                                                   IID_PPV_ARGS(&root))) &&
                    SUCCEEDED(root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&it)))) {
                    ComPtr<IShellItem> item;
                    while (it->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
                        PWSTR name = nullptr, id = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) &&
                            SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id))) {
                            auto i = send(50, LB_ADDSTRING, 0, LPARAM(name));
                            send(50, LB_SETITEMDATA, i, catalog.size());
                            catalog.push_back({apps + id, name});
                        }
                        CoTaskMemFree(name);
                        CoTaskMemFree(id);
                    }
                }
                send(50, LB_SETCURSEL, 0);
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
                for (int i = 0; i < 8; i++)
                    SetDlgItemInt(h, 20 + i, *vals[i], FALSE);
                CheckDlgButton(h, 11, cfg.edge);
                EnableWindow(GetDlgItem(h, 11), cfg.mode == Mode::Intelligent);
                CheckDlgButton(h, 30, cfg.motion);
                CheckDlgButton(h, 31, cfg.eco);
                CheckDlgButton(h, 32, startup());
                SetDlgItemTextW(h, 33, status.c_str());
            }
            return TRUE;
        }
        if (m != WM_COMMAND)
            return FALSE;
        int k = LOWORD(w);
        if (k == 10)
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
            EndDialog(h, k);
        if (k == IDOK || (k == 50 && HIWORD(w) == LBN_DBLCLK)) {
            if (GetDlgItem(h, 50)) {
                int i = int(send(50, LB_GETITEMDATA, send(50, LB_GETCURSEL)));
                if (i < 0 || i >= int(catalog.size()))
                    return TRUE;
                pin = catalog[i];
            } else if (GetDlgItem(h, 40)) {
                wchar_t text[4096]{};
                GetDlgItemTextW(h, 40, text, 4096);
                pin.name = text;
                GetDlgItemTextW(h, 41, text, 4096);
                pin.icon = text;
            } else {
                int lo[] = {24, 0, 0, 0, 25, 0, 0, 0}, hi[] = {100, 32, 70, 150, 100, 42, 24, 95}, v[8];
                for (int i = 0; i < 8; i++) {
                    BOOL ok;
                    v[i] = GetDlgItemInt(h, 20 + i, &ok, FALSE);
                    if (!ok || v[i] < lo[i] || v[i] > hi[i]) {
                        auto s = L"请输入 " + std::to_wstring(lo[i]) + L" 到 " + std::to_wstring(hi[i]) +
                                 L" 之间的整数。";
                        SetDlgItemTextW(h, 33, s.c_str());
                        SetFocus(GetDlgItem(h, 20 + i));
                        return TRUE;
                    }
                }
                bool enable = IsDlgButtonChecked(h, 32);
                if (enable != startup() && !startup(true, enable)) {
                    SetDlgItemTextW(h, 33, L"无法更改开机启动设置");
                    return TRUE;
                }
                for (int i = 0; i < 8; i++)
                    *vals[i] = v[i];
                cfg.mode = Mode(selected(10));
                cfg.monitor = monitors.at(selected(12));
                cfg.side = selected(13);
                cfg.theme = selected(14);
                cfg.edge = IsDlgButtonChecked(h, 11);
                cfg.motion = IsDlgButtonChecked(h, 30);
                cfg.eco = IsDlgButtonChecked(h, 31);
            }
            EndDialog(h, IDOK);
        }
        return TRUE;
    }
};
} // namespace settings
