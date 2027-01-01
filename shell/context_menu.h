#pragma once
#include "integration.h"
#include <commctrl.h>

namespace integration {
// Shell extensions may populate nested menus and draw their own items while TrackPopupMenu runs.
class ShellMenu {
    static constexpr UINT first = 0x4000, last = 0x7fff;
    HMENU popup{};
    wstring path;
    ComPtr<IContextMenu> menu;
    ComPtr<IContextMenu2> menu2;
    ComPtr<IContextMenu3> menu3;

    void populate() {
        DeleteMenu(popup, 0, MF_BYPOSITION);
        ComPtr<IShellItem> item;
        if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) &&
            SUCCEEDED(item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&menu))) &&
            SUCCEEDED(menu->QueryContextMenu(popup, 0, first, last, CMF_NORMAL)) &&
            GetMenuItemCount(popup) > 0) {
            if (FAILED(menu.As(&menu3)))
                menu.As(&menu2);
            return;
        }
        menu.Reset();
        for (int i = GetMenuItemCount(popup) - 1; i >= 0; --i)
            DeleteMenu(popup, i, MF_BYPOSITION);
        AppendMenuW(popup, MF_GRAYED, 0, i18n::tr(L"此项目暂无系统命令"));
    }
    static LRESULT CALLBACK forward(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<ShellMenu*>(data);
        if (msg == WM_INITMENUPOPUP && HMENU(w) == self.popup && !self.path.empty()) {
            self.populate();
            self.path.clear();
        }
        if (msg == WM_INITMENUPOPUP || msg == WM_MENUCHAR ||
            ((msg == WM_DRAWITEM || msg == WM_MEASUREITEM) && !w)) {
            LRESULT result{};
            if (self.menu3 && self.menu3->HandleMenuMsg2(msg, w, l, &result) == S_OK)
                return result;
            if (self.menu2 && self.menu2->HandleMenuMsg(msg, w, l) == S_OK)
                return TRUE;
        }
        return DefSubclassProc(h, msg, w, l);
    }

  public:
    void append(HMENU parent, const Pin& pin) {
        path = fileTarget(pin.path);
        if (!path.starts_with(L"shell:") && !fs::path(path).is_absolute())
            return;
        popup = CreatePopupMenu();
        AppendMenuW(popup, MF_GRAYED, 0, i18n::tr(L"正在读取…"));
        AppendMenuW(parent, MF_POPUP, UINT_PTR(popup), i18n::tr(L"系统右键菜单"));
    }
    int track(HWND owner, HMENU root, POINT point) {
        if (popup)
            SetWindowSubclass(owner, forward, 1, DWORD_PTR(this));
        UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON;
        if (!popup)
            flags |= TPM_NONOTIFY;
        int id = TrackPopupMenuEx(root, flags, point.x, point.y, owner, nullptr);
        if (popup)
            RemoveWindowSubclass(owner, forward, 1);
        if (!menu || id < int(first) || id > int(last))
            return id;
        CMINVOKECOMMANDINFOEX info{sizeof info};
        info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
        info.hwnd = owner;
        info.lpVerb = MAKEINTRESOURCEA(id - first);
        info.lpVerbW = MAKEINTRESOURCEW(id - first);
        info.ptInvoke = point;
        info.nShow = SW_SHOWNORMAL;
        HRESULT result = menu->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&info));
        if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
            MessageBoxW(owner, i18n::tr(L"无法执行所选的系统命令。"), L"PrismDock", MB_ICONWARNING);
        return 0;
    }
};
} // namespace integration
