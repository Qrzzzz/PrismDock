#include "core/library_categories.h"
#include <cassert>

int wmain() {
    using namespace library_categories;

    // 1. Parse fenced Markdown block with bullets, numbering, pipes, duplicates, and [Hidden]
    const wstring sample =
        L"好的，这是为您整理的分类：\r\n"
        L"```ini\r\n"
        L"[AI 工具]\r\n"
        L"- Cursor | Cursor.exe | Cursor\r\n"
        L"2. ChatGPT\r\n"
        L"\r\n"
        L"[开发与终端]\r\n"
        L"Visual Studio Code\r\n"
        L"Windows Terminal\r\n"
        L"cursor\r\n" // duplicate of Cursor above (case-insensitive) -> must be ignored
        L"\r\n"
        L"[AI 工具]\r\n" // repeated section -> must merge into first [AI 工具]
        L"Claude\r\n"
        L"\r\n"
        L"[空分组]\r\n" // empty section -> must be pruned
        L"\r\n"
        L"[Hidden]\r\n"
        L"NVIDIA FrameView SDK\r\n"
        L"Python 3.12 Manuals | hh.exe | Python\r\n"
        L"```\r\n"
        L"完成！";

    Overrides ov = parse(sample);
    assert(ov.groupCount() == 2);
    assert(ov.groups[0].first == L"AI 工具");
    assert(ov.groups[1].first == L"开发与终端");
    assert(ov.groups[0].second.size() == 3); // Cursor, ChatGPT, Claude
    assert(ov.groups[1].second.size() == 2); // Visual Studio Code, Windows Terminal
    assert(ov.mappedCount() == 5);
    assert(ov.hiddenCount() == 2);
    assert(ov.appToGroup.at(L"cursor") == L"AI 工具");
    assert(ov.appToGroup.at(L"claude") == L"AI 工具");
    assert(ov.appToGroup.at(L"visual studio code") == L"开发与终端");
    assert(ov.hiddenApps.contains(L"nvidia frameview sdk"));
    assert(ov.hiddenApps.contains(L"python 3.12 manuals"));

    // 2. Round-trip serialize -> parse
    wstring serialized = serialize(ov);
    Overrides rt = parse(serialized);
    assert(rt.groupCount() == ov.groupCount());
    assert(rt.mappedCount() == ov.mappedCount());
    assert(rt.hiddenCount() == ov.hiddenCount());
    assert(rt.groups[0].first == L"AI 工具");
    assert(rt.groups[1].first == L"开发与终端");

    // 3. Chinese hidden section & CJK brackets fallback
    Overrides cjk = parse(L"【隐藏】\n驱动伴侣\n【效率】\nNotion\n");
    assert(cjk.groupCount() == 1);
    assert(cjk.groups[0].first == L"效率");
    assert(cjk.hiddenApps.contains(L"驱动伴侣"));

    // 4. Prompt builder includes target file path, count, and catalog items
    vector<CatalogItem> catalog = {
        {L"Cursor", L"Cursor.exe", L"Cursor"},
        {L"微信", L"WeChat.exe", L"微信"},
    };
    fs::path fakePath = L"C:\\PrismDock\\AppLibrary.categories.ini";
    wstring zhPrompt = buildAgentPrompt(catalog, fakePath, Language::ZhCN);
    assert(zhPrompt.find(fakePath.wstring()) != wstring::npos);
    assert(zhPrompt.find(L"共 2 项") != wstring::npos);
    assert(zhPrompt.find(L"Cursor | Cursor.exe | Cursor") != wstring::npos);
    assert(zhPrompt.find(L"微信 | WeChat.exe | 微信") != wstring::npos);

    wstring enPrompt = buildAgentPrompt(catalog, fakePath, Language::En);
    assert(enPrompt.find(fakePath.wstring()) != wstring::npos);
    assert(enPrompt.find(L"2 items") != wstring::npos);
    assert(enPrompt.find(L"[Hidden]") != wstring::npos);

    return 0;
}
