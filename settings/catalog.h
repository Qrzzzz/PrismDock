#pragma once
#include "shell/integration.h"
#include <commctrl.h>
namespace settings {
struct Catalog {
    struct Entry {
        Pin pin;
        bool extra = false, checked = false;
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
    void init(HWND h) {
        list = GetDlgItem(h, 50);
        SendDlgItemMessageW(h, 51, EM_SETCUEBANNER, TRUE, LPARAM(L"搜索应用"));
        SendMessageW(list, LB_SETITEMHEIGHT, 0, MulDiv(44, GetDpiForWindow(h), 96));
        ComPtr<IShellItem> root;
        ComPtr<IEnumShellItems> it;
        if (SUCCEEDED(
                SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&root))) &&
            SUCCEEDED(root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&it)))) {
            ComPtr<IShellItem> item;
            while (it->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
                PWSTR name = nullptr, id = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) &&
                    SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id))) {
                    entries.push_back({{apps + id, name}, auxiliary(wstring(name) + L" " + id)});
                }
                CoTaskMemFree(name);
                CoTaskMemFree(id);
            }
        }
        std::sort(entries.begin(), entries.end(), [](auto& a, auto& b) {
            int order = lstrcmpiW(a.pin.name.c_str(), b.pin.name.c_str());
            return order ? order < 0 : a.extra < b.extra;
        });
        for (size_t i = 1; i < entries.size(); i++)
            if (!lstrcmpiW(entries[i - 1].pin.name.c_str(), entries[i].pin.name.c_str()))
                entries[i].extra = true;
        filter(h);
    }
    Entry& row(int i) { return entries[SendMessageW(list, LB_GETITEMDATA, i, 0)]; }
    void sync(HWND h) {
        int n = int(SendMessageW(list, LB_GETCOUNT, 0, 0));
        for (int i = 0; i < n; i++)
            row(i).checked = SendMessageW(list, LB_GETSEL, i, 0) > 0;
        auto count = std::count_if(entries.begin(), entries.end(), [](auto& e) { return e.checked; });
        auto label = L"已选 " + std::to_wstring(count) + L" 个应用";
        SetDlgItemTextW(h, 53, label.c_str());
        EnableWindow(GetDlgItem(h, IDOK), count > 0);
    }
    void filter(HWND h) {
        wchar_t q[256]{};
        GetDlgItemTextW(h, 51, q, 256);
        bool all = IsDlgButtonChecked(h, 52);
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < entries.size(); i++) {
            auto& e = entries[i];
            if (!all && e.extra)
                continue;
            if (*q && FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | NORM_IGNORECASE,
                                      e.pin.name.c_str(), -1, q, -1, nullptr, nullptr, nullptr, 0) < 0)
                continue;
            auto index = SendMessageW(list, LB_ADDSTRING, 0, LPARAM(e.pin.name.c_str()));
            SendMessageW(list, LB_SETITEMDATA, index, i);
            if (e.checked)
                SendMessageW(list, LB_SETSEL, TRUE, index);
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
        sync(h);
    }
    void draw(DRAWITEMSTRUCT& d) {
        if (d.itemID == UINT(-1))
            return;
        auto& e = row(d.itemID);
        if (!e.icon)
            e.icon = integration::load(e.pin);
        auto r = d.rcItem;
        int unit = (r.bottom - r.top) / 4;
        bool on = d.itemState & ODS_SELECTED;
        auto dc = d.hDC;
        SetDCBrushColor(dc, on ? RGB(222, 239, 255) : RGB(255, 255, 255));
        FillRect(dc, &r, HBRUSH(GetStockObject(DC_BRUSH)));
        int side = unit * 3;
        if (e.icon->image)
            DrawIconEx(dc, r.left + unit, r.top + unit / 2, e.icon->image, side, side, 0, nullptr, DI_NORMAL);
        RECT check{r.right - 3 * unit, r.top + unit, r.right - unit, r.top + 3 * unit};
        DrawFrameControl(dc, &check, DFC_BUTTON, DFCS_BUTTONCHECK | (on ? DFCS_CHECKED : 0));
        r.left += 5 * unit;
        r.right -= 4 * unit;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(28, 40, 54));
        DrawTextW(dc, e.pin.name.c_str(), -1, &r, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (d.itemState & ODS_FOCUS)
            DrawFocusRect(dc, &d.rcItem);
    }
};
} // namespace settings
