#pragma once
#include "base.h"
#include <initializer_list>
#include <string_view>

enum class Language : int {
    Auto = 0,
    ZhCN = 1,
    ZhTW = 2,
    En = 3,
    Ja = 4,
    Ko = 5,
};

namespace i18n {

constexpr int languageCount = 6;

inline Language detectSystem() {
    LANGID lid = GetUserDefaultUILanguage();
    WORD primary = PRIMARYLANGID(lid);
    WORD sub = SUBLANGID(lid);
    if (primary == LANG_CHINESE) {
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG ||
            sub == SUBLANG_CHINESE_MACAU)
            return Language::ZhTW;
        return Language::ZhCN;
    }
    if (primary == LANG_JAPANESE)
        return Language::Ja;
    if (primary == LANG_KOREAN)
        return Language::Ko;
    return Language::En;
}

inline Language resolve(Language lang) {
    int raw = int(lang);
    if (raw < 0 || raw >= languageCount || lang == Language::Auto)
        return detectSystem();
    return lang;
}

void set(Language lang);
inline void set(int lang) { set(Language(std::clamp(lang, 0, languageCount - 1))); }
Language current();
const wchar_t* fontFace();
const wchar_t* tr(const wchar_t* zhCN);

inline wstring fmt(const wchar_t* zhCN, std::initializer_list<std::wstring_view> args) {
    wstring out(tr(zhCN));
    int index = 0;
    for (auto arg : args) {
        wstring token = L"{" + std::to_wstring(index++) + L"}";
        size_t pos = 0;
        while ((pos = out.find(token, pos)) != wstring::npos) {
            out.replace(pos, token.size(), arg.data(), arg.size());
            pos += arg.size();
        }
    }
    return out;
}

} // namespace i18n
