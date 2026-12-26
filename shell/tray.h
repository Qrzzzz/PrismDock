#pragma once
#include "core/base.h"
#include <uiautomation.h>

namespace integration {
// QQNT uses Electron's Windows notification host. Resolve the current registration,
// since restarting the client changes the HWND and recreating the icon can change its ID.
// https://github.com/electron/electron/blob/main/shell/browser/ui/win/notify_icon_host.cc
inline bool invokeQQ(DWORD pid) {
    HWND host = nullptr;
    while ((host = FindWindowExW(nullptr, host, L"Electron_NotifyIconHostWindow", nullptr))) {
        DWORD owner = 0;
        GetWindowThreadProcessId(host, &owner);
        if (owner != pid)
            continue;
        for (UINT i = 2; i <= 64; i++) {
            NOTIFYICONIDENTIFIER icon{sizeof icon, host, i};
            RECT rect{};
            if (SUCCEEDED(Shell_NotifyIconGetRect(&icon, &rect)))
                return PostMessageW(host, WM_APP + 1, i, WM_LBUTTONDOWN) != FALSE;
        }
    }
    return false;
}
// Invoke the client's own notification icon. Never force a hidden Qt/Chromium surface on screen.
inline bool invokeTray(bool qq) {
    ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))))
        return false;
    ComPtr<IUIAutomationCondition> all;
    if (FAILED(automation->CreateTrueCondition(&all)))
        return false;
    auto find = [&](HWND window, bool chevron) -> ComPtr<IUIAutomationInvokePattern> {
        ComPtr<IUIAutomationElement> root;
        ComPtr<IUIAutomationElementArray> elements;
        if (!window || FAILED(automation->ElementFromHandle(window, &root)) ||
            FAILED(root->FindAll(TreeScope_Descendants, all.Get(), &elements)))
            return {};
        int count = 0;
        elements->get_Length(&count);
        for (int i = 0; i < count; i++) {
            ComPtr<IUIAutomationElement> item;
            if (FAILED(elements->GetElement(i, &item)))
                continue;
            auto property = [&](auto read) {
                BSTR value = nullptr;
                (item.Get()->*read)(&value);
                wstring result = value ? value : L"";
                SysFreeString(value);
                return result;
            };
            auto id = property(&IUIAutomationElement::get_CurrentAutomationId);
            if (chevron ? id != L"SystemTrayIcon" : id != L"NotifyItemIcon")
                continue;
            auto name = property(&IUIAutomationElement::get_CurrentName);
            name.erase(0, name.find_first_not_of(L" \t\r\n"));
            auto matches = [&](wstring app) {
                if (!name.starts_with(app))
                    return false;
                return name.size() == app.size() || wcschr(L" :：(\n（-", name[app.size()]);
            };
            bool wanted = chevron ? (!_wcsicmp(name.c_str(), L"Show Hidden Icons") ||
                                     name == L"显示隐藏的图标" || name == L"显示隐藏图标")
                          : qq    ? matches(L"QQ")
                                  : (matches(L"WeChat") || matches(L"Weixin") || matches(L"微信"));
            if (!wanted)
                continue;
            ComPtr<IUIAutomationInvokePattern> pattern;
            if (SUCCEEDED(item->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&pattern))))
                return pattern;
        }
        return {};
    };
    auto tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (auto icon = find(tray, false))
        return SUCCEEDED(icon->Invoke());
    auto overflow = []() -> HWND {
        HWND w = nullptr;
        while ((w = FindWindowExW(nullptr, w, L"TopLevelWindowForOverflowXamlIsland", nullptr)))
            if (IsWindowVisible(w))
                return w;
        return nullptr;
    };
    ComPtr<IUIAutomationInvokePattern> button;
    if (!IsWindowVisible(overflow())) {
        button = find(tray, true);
        if (!button || FAILED(button->Invoke()))
            return false;
    }
    bool invoked = false;
    for (int i = 0; i < 12 && !invoked; i++) {
        Sleep(70);
        if (auto icon = find(overflow(), false))
            invoked = SUCCEEDED(icon->Invoke());
    }
    if (button && !invoked) {
        Sleep(160);
        if (IsWindowVisible(overflow()))
            button->Invoke();
    }
    return invoked;
}
} // namespace integration
