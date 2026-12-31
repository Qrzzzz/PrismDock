#pragma once
#include "shell/integration.h"

namespace status {
// Restrict recognition to explicit counters and task percentages. Never retain the title.
inline int unread(std::wstring_view title) {
    if (title.size() < 3)
        return 0;
    auto first = title[0];
    wchar_t close = first == '('     ? ')'
                    : first == '['   ? ']'
                    : first == L'（' ? L'）'
                    : first == L'【' ? L'】'
                                     : 0;
    if (!close)
        return 0;
    size_t i = 1;
    int count = 0;
    while (i < title.size() && i <= 4 && title[i] >= '0' && title[i] <= '9')
        count = count * 10 + (title[i++] - '0');
    if (i < title.size() && title[i] == '+') {
        if (count == 99)
            count = 100;
        ++i;
    }
    if (i >= title.size() || title[i] != close || (count >= 1900 && count <= 2100))
        return 0;
    return std::min(100, count);
}
inline int progress(std::wstring_view title) {
    auto end = title.find_first_of(L"%％");
    if (end == wstring::npos || !end)
        return -1;
    auto start = end;
    while (start && title[start - 1] >= '0' && title[start - 1] <= '9')
        --start;
    if (start == end || end - start > 3 || (start && (title[start - 1] == '.' || title[start - 1] == ',')))
        return -1;
    bool task = start == 0 || (start == 1 && (title[0] == '[' || title[0] == '(' || title[0] == L'【'));
    for (auto word : {L"下载", L"上传", L"复制", L"传输", L"安装", L"解压", L"已完成", L"进度", L"导出",
                      L"download", L"upload", L"copying", L"complete", L"install", L"progress", L"export"})
        if (title.find(word) != wstring::npos)
            task = true;
    if (!task)
        return -1;
    int value = 0;
    while (start < end)
        value = value * 10 + (title[start++] - '0');
    return value < 100 ? value : -1;
}
enum class Mark { Unread, Light, Dark, SelectedLight, SelectedDark };
inline int keycapBox(float dpi) {
    return std::max(16, int(std::round(20 * std::max(1.f, dpi))));
}
inline int keycapShadow(float dpi) {
    return std::max(6, int(std::round(9 * std::max(1.f, dpi))));
}
inline int keycapSpan(float dpi) {
    return keycapBox(dpi) + 2 * keycapShadow(dpi);
}
integration::Icon badge(int number, Mark mark, float dpi = 1.f);
} // namespace status
