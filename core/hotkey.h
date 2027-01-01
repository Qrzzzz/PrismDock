#pragma once
#include "base.h"
#include "i18n.h"

namespace hotkey {
constexpr int copilot = ((MOD_WIN | MOD_SHIFT) << 8) | VK_F23;
constexpr int space = ((MOD_CONTROL | MOD_ALT) << 8) | VK_SPACE;
inline int chord(int saved) {
    return saved == 1 ? copilot : saved == 2 ? space : saved;
}
inline UINT modifiers() {
    auto pressed = [](int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; };
    return (pressed(VK_CONTROL) ? MOD_CONTROL : 0) | (pressed(VK_MENU) ? MOD_ALT : 0) |
           (pressed(VK_SHIFT) ? MOD_SHIFT : 0) | (pressed(VK_LWIN) || pressed(VK_RWIN) ? MOD_WIN : 0);
}
inline bool modifier(UINT k) {
    return k == VK_LWIN || k == VK_RWIN || (k >= VK_LSHIFT && k <= VK_RMENU) ||
           (k >= VK_SHIFT && k <= VK_MENU);
}
inline wstring name(int binding) {
    if (!binding)
        return i18n::tr(L"点击录入快捷键");
    if (binding == copilot)
        return i18n::tr(L"Copilot 键");
    int mods = binding >> 8, key = binding & 255;
    wstring result;
    if (mods & MOD_CONTROL)
        result += L"Ctrl + ";
    if (mods & MOD_ALT)
        result += L"Alt + ";
    if (mods & MOD_SHIFT)
        result += L"Shift + ";
    if (mods & MOD_WIN)
        result += L"Win + ";
    if (!key)
        return result + L"…";
    if (key >= VK_F1 && key <= VK_F24)
        return result + L"F" + std::to_wstring(key - VK_F1 + 1);
    if (key == VK_SPACE)
        return result + i18n::tr(L"空格");
    auto scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
    wchar_t label[64]{};
    GetKeyNameTextW(((scan & 255) << 16) | ((scan >> 8) ? (1 << 24) : 0), label, 64);
    return result + label;
}
} // namespace hotkey
