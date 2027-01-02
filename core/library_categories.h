#pragma once
#include "base.h"
#include "i18n.h"
#include <cwctype>
#include <unordered_map>
#include <unordered_set>

namespace library_categories {

inline fs::path filePath() { return folder() / L"AppLibrary.categories.ini"; }

struct CatalogItem {
    wstring displayName;
    wstring exeName;
    wstring startMenuFolder;
};

struct Overrides {
    // Ordered list of (groupTitle, [originalAppNames...])
    vector<std::pair<wstring, vector<wstring>>> groups;
    // Original names placed under [Hidden]
    vector<wstring> hiddenNames;
    // Fast lookup tables keyed by lowercase trimmed displayName
    std::unordered_map<wstring, wstring> appToGroup;
    std::unordered_set<wstring> hiddenApps;

    bool empty() const { return appToGroup.empty() && hiddenApps.empty(); }
    size_t groupCount() const { return groups.size(); }
    size_t mappedCount() const { return appToGroup.size(); }
    size_t hiddenCount() const { return hiddenApps.size(); }
};

inline wstring trimCopy(std::wstring_view s) {
    auto isSpace = [](wchar_t ch) {
        return std::iswspace(ch) != 0 || ch == 0xFEFF || ch == 0x3000;
    };
    size_t start = 0, end = s.size();
    while (start < end && isSpace(s[start]))
        ++start;
    while (end > start && isSpace(s[end - 1]))
        --end;
    return wstring(s.substr(start, end - start));
}

inline wstring toLowerTrim(std::wstring_view s) {
    wstring out = trimCopy(s);
    for (auto& ch : out)
        ch = wchar_t(std::towlower(ch));
    return out;
}

inline bool isHiddenSection(std::wstring_view lowerSection) {
    return lowerSection == L"hidden" || lowerSection == L"hide" || lowerSection == L"隐藏" ||
           lowerSection == L"隱藏" || lowerSection == L"非表示" || lowerSection == L"숨김";
}

inline bool isNoiseApp(const wstring& name, const wstring& path, const wstring& targetPath) {
    auto n = toLowerTrim(name);
    auto p = toLowerTrim(path);
    auto t = toLowerTrim(targetPath);
    if (n.empty() || n.starts_with(L"ms-resource:") || p.find(L"ms-resource:") != wstring::npos)
        return true;

    auto containsAny = [](const wstring& text, std::initializer_list<const wchar_t*> needles) {
        if (text.empty())
            return false;
        for (auto needle : needles)
            if (text.find(needle) != wstring::npos)
                return true;
        return false;
    };

    if (containsAny(n, {L"windows terminal", L"终端", L"计算器", L"calculator", L"记事本", L"notepad",
                        L"画图", L"paint", L"照片", L"photos", L"截图", L"snipping", L"设置",
                        L"settings", L"时钟", L"clock", L"日历", L"calendar", L"相机", L"camera",
                        L"录音", L"recorder", L"商店", L"store", L"天气", L"weather", L"资源管理器",
                        L"explorer", L"任务管理器", L"task manager", L"控制面板", L"control panel",
                        L"powershell", L"命令提示符", L"command prompt"})) {
        if (containsAny(n, {L"uninstall", L"卸载", L"解除安装", L"readme", L"帮助文档", L"manual"}))
            return true;
        return false;
    }

    if (containsAny(n, {L"uninstall",        L"卸载",            L"解除安装",        L"unins0",
                        L"readme",           L"read me",         L"帮助文档",        L"说明文档",
                        L"用户手册",         L"使用说明",        L"release notes",   L"更新日志",
                        L"documentation",    L"manual",          L"manuals",         L"module docs",
                        L"license",          L"许可证",          L"官方网站",        L"homepage",
                        L"visit ",           L"website",         L"bug report",      L"修复工具",
                        L"character map",    L"字符映射表",      L"steps recorder",  L"步骤记录器",
                        L"quick assist",     L"快速助手",        L"live captions",   L"实时字幕",
                        L"narrator",         L"讲述人",          L"magnifier",       L"放大镜",
                        L"on-screen keyboard", L"屏幕键盘",      L"voice access",    L"语音访问",
                        L"speech recognition", L"get started",   L"入门",            L"get help",
                        L"获取帮助",         L"feedback hub",    L"反馈中心",        L"cortana",
                        L"mixed reality",    L"odbc data",       L"iscsi",           L"component services",
                        L"computer management", L"event viewer", L"local security policy",
                        L"performance monitor", L"print management", L"recovery drive",
                        L"system configuration", L"system information", L"task scheduler",
                        L"memory diagnostic", L"add to archive", L"windows 备份",    L"windows backup",
                        L"tips",             L"提示"}))
        return true;

    if (containsAny(p, {L"windowsadministrativetools", L"microsoft.gethelp_", L"microsoft.getstarted_",
                        L"microsoft.windowsfeedbackhub_", L"microsoft.549981c3f5f10_",
                        L"microsoft.windowsbackup", L"unins0", L"uninstall"}) ||
        containsAny(t, {L"unins0", L"uninstall", L".chm", L".hlp", L".txt", L".html", L".htm", L".pdf"}))
        return true;

    return false;
}

inline wstring utf8ToWide(std::string_view utf8) {
    if (utf8.size() >= 3 && static_cast<unsigned char>(utf8[0]) == 0xEF &&
        static_cast<unsigned char>(utf8[1]) == 0xBB && static_cast<unsigned char>(utf8[2]) == 0xBF)
        utf8.remove_prefix(3);
    if (utf8.empty())
        return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    if (needed <= 0)
        return {};
    wstring out(size_t(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), out.data(), needed);
    return out;
}

inline std::string wideToUtf8(std::wstring_view wide) {
    if (wide.empty())
        return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
        return {};
    std::string out(size_t(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

inline wstring extractFencedIni(std::wstring_view text) {
    // Prefer the first Markdown fenced code block that actually contains a [Section] header.
    size_t pos = 0;
    while (pos < text.size()) {
        size_t fenceStart = text.find(L"```", pos);
        if (fenceStart == std::wstring_view::npos)
            break;
        size_t lineEnd = text.find(L'\n', fenceStart + 3);
        if (lineEnd == std::wstring_view::npos)
            break;
        size_t fenceEnd = text.find(L"```", lineEnd + 1);
        if (fenceEnd == std::wstring_view::npos)
            fenceEnd = text.size();
        std::wstring_view body = text.substr(lineEnd + 1, fenceEnd - (lineEnd + 1));
        if (body.find(L'[') != std::wstring_view::npos && body.find(L']') != std::wstring_view::npos)
            return wstring(body);
        pos = fenceEnd + 3;
    }
    return wstring(text);
}

inline wstring cleanAppLine(std::wstring_view raw) {
    wstring s = trimCopy(raw);
    if (s.empty())
        return {};
    // Strip accidental Markdown bullet prefixes (- , * , • )
    if (s.size() >= 2 && (s[0] == L'-' || s[0] == L'*' || s[0] == L'\u2022') &&
        (s[1] == L' ' || s[1] == L'\t')) {
        s = trimCopy(std::wstring_view(s).substr(2));
    } else {
        // Strip accidental numbered list prefixes (1. , 2) , 3、)
        size_t digits = 0;
        while (digits < s.size() && s[digits] >= L'0' && s[digits] <= L'9')
            ++digits;
        if (digits > 0 && digits < s.size() &&
            (s[digits] == L'.' || s[digits] == L')' || s[digits] == L'、')) {
            size_t next = digits + 1;
            if (next < s.size() && (s[next] == L' ' || s[next] == L'\t' || s[digits] == L'、'))
                s = trimCopy(std::wstring_view(s).substr(next));
        }
    }
    // Strip accidental copied catalog columns ("AppName | exe | folder")
    if (size_t pipe = s.find(L" | "); pipe != wstring::npos)
        s = trimCopy(std::wstring_view(s).substr(0, pipe));
    else if (size_t pipe2 = s.find(L'|'); pipe2 != wstring::npos && pipe2 > 0)
        s = trimCopy(std::wstring_view(s).substr(0, pipe2));

    // Strip matching outer quotes if any
    if (s.size() >= 2 &&
        ((s.front() == L'"' && s.back() == L'"') || (s.front() == L'\'' && s.back() == L'\'')))
        s = trimCopy(std::wstring_view(s).substr(1, s.size() - 2));
    return s;
}

inline Overrides parse(std::wstring_view rawText) {
    Overrides ov;
    wstring source = extractFencedIni(rawText);

    std::unordered_map<wstring, size_t> groupIndexByLower;
    bool inSection = false;
    bool inHidden = false;
    size_t currentGroupIdx = 0;

    size_t pos = 0;
    while (pos <= source.size()) {
        size_t nl = source.find(L'\n', pos);
        std::wstring_view lineView =
            nl == wstring::npos ? std::wstring_view(source).substr(pos)
                                : std::wstring_view(source).substr(pos, nl - pos);
        pos = nl == wstring::npos ? source.size() + 1 : nl + 1;

        wstring line = trimCopy(lineView);
        if (line.empty())
            continue;
        if (line.starts_with(L"```") || line.starts_with(L"#") || line.starts_with(L";") ||
            line.starts_with(L"//"))
            continue;

        // Section header: [Group Name] or accidental 【Group Name】
        bool isBracket = (line.size() >= 3 && line.front() == L'[' && line.back() == L']');
        bool isCjkBracket = (line.size() >= 3 && line.front() == L'【' && line.back() == L'】');
        if (isBracket || isCjkBracket) {
            wstring header = trimCopy(std::wstring_view(line).substr(1, line.size() - 2));
            if (header.empty())
                continue;
            wstring lowerHeader = toLowerTrim(header);
            inSection = true;
            if (isHiddenSection(lowerHeader)) {
                inHidden = true;
            } else {
                inHidden = false;
                auto it = groupIndexByLower.find(lowerHeader);
                if (it != groupIndexByLower.end()) {
                    currentGroupIdx = it->second;
                } else {
                    currentGroupIdx = ov.groups.size();
                    groupIndexByLower.emplace(lowerHeader, currentGroupIdx);
                    ov.groups.emplace_back(header, vector<wstring>{});
                }
            }
            continue;
        }

        if (!inSection)
            continue;

        wstring appName = cleanAppLine(line);
        if (appName.empty())
            continue;
        wstring key = toLowerTrim(appName);
        if (key.empty() || ov.appToGroup.contains(key) || ov.hiddenApps.contains(key))
            continue;

        if (inHidden) {
            ov.hiddenApps.insert(key);
            ov.hiddenNames.push_back(std::move(appName));
        } else {
            ov.appToGroup.emplace(key, ov.groups[currentGroupIdx].first);
            ov.groups[currentGroupIdx].second.push_back(std::move(appName));
        }
    }

    // Remove empty groups that had no valid entries
    ov.groups.erase(
        std::remove_if(ov.groups.begin(), ov.groups.end(), [](const auto& g) { return g.second.empty(); }),
        ov.groups.end());
    return ov;
}

inline wstring serialize(const Overrides& ov) {
    wstring out;
    bool first = true;
    for (const auto& [title, names] : ov.groups) {
        if (names.empty())
            continue;
        if (!first)
            out += L"\r\n";
        first = false;
        out += L"[" + title + L"]\r\n";
        for (const auto& name : names)
            out += name + L"\r\n";
    }
    if (!ov.hiddenNames.empty()) {
        if (!first)
            out += L"\r\n";
        out += L"[Hidden]\r\n";
        for (const auto& name : ov.hiddenNames)
            out += name + L"\r\n";
    }
    return out;
}

inline bool loadFromFile(Overrides& out, fs::file_time_type* outMtime = nullptr,
                         const fs::path& path = filePath()) {
    out = {};
    std::error_code ec;
    if (!fs::exists(path, ec) || !fs::is_regular_file(path, ec))
        return false;
    if (outMtime)
        *outMtime = fs::last_write_time(path, ec);
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    out = parse(utf8ToWide(bytes));
    return !out.empty();
}

inline bool saveToFile(const Overrides& ov, const fs::path& path = filePath()) {
    if (ov.empty())
        return false;
    std::string utf8 = wideToUtf8(serialize(ov));
    std::error_code ec;
    fs::path tmp = path;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out.write(utf8.data(), std::streamsize(utf8.size()));
        if (!out.good())
            return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        std::ofstream direct(path, std::ios::binary | std::ios::trunc);
        if (!direct)
            return false;
        direct.write(utf8.data(), std::streamsize(utf8.size()));
        fs::remove(tmp, ec);
        return direct.good();
    }
    return true;
}

inline bool removeFile(const fs::path& path = filePath()) {
    std::error_code ec;
    return fs::remove(path, ec);
}

inline bool fileChanged(fs::file_time_type lastMtime, bool hadFile, const fs::path& path = filePath()) {
    std::error_code ec;
    bool exists = fs::exists(path, ec) && fs::is_regular_file(path, ec);
    if (exists != hadFile)
        return true;
    if (!exists)
        return false;
    auto current = fs::last_write_time(path, ec);
    return ec || current != lastMtime;
}

inline bool copyTextToClipboard(HWND owner, const wstring& text) {
    if (!OpenClipboard(owner))
        return false;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) {
        CloseClipboard();
        return false;
    }
    if (void* ptr = GlobalLock(mem)) {
        memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(mem);
    }
    bool ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
    if (!ok)
        GlobalFree(mem);
    CloseClipboard();
    return ok;
}

inline bool readTextFromClipboard(HWND owner, wstring& out) {
    out.clear();
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(owner))
        return false;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data) {
        if (const wchar_t* ptr = static_cast<const wchar_t*>(GlobalLock(data))) {
            out.assign(ptr);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return !out.empty();
}

inline wstring buildAgentPrompt(const vector<CatalogItem>& items, const fs::path& targetFile = filePath(),
                                Language lang = i18n::current()) {
    bool isChinese = (lang == Language::ZhCN || lang == Language::ZhTW);
    wstring p;
    p.reserve(2400 + items.size() * 48);

    if (isChinese) {
        p += L"你是 Windows 桌面整理专家，请帮我为 PrismDock 的全屏 App 资源库重新设计分组并完成全量分类。\r\n\r\n";
        p += L"【一、分组设计原则（针对 3~4 列方形卡片网格）】\r\n";
        p += L"1. 因人制宜：先通读下方完整应用清单，根据我电脑上实际安装的软件结构自定义最贴合的分组名（例如开发软件多可设「开发与终端」，AI 工具多可设「AI 工具」，设计软件多可设「设计与创意」等），不必拘泥于固定模板。\r\n";
        p += L"2. 分组数量：控制在 6~10 个可见分组（理想 7~9 个）。尽量避免只有 1~2 个应用的零散小分组；少量零散软件可合并到相近大类，实在无法归类的放进「其他」。\r\n";
        p += L"3. 分类名长度：必须简短干净，中文 2~6 字（英文 1~2 词），禁止加 Emoji、序号或多余标点，防止在卡片下方被截断。\r\n";
        p += L"4. 排序即展示顺序：按日常使用频次从高到低排列分组（常用核心分组靠前，系统工具靠后，「其他」放倒数第二，[Hidden] 放最后）。\r\n\r\n";
        p += L"【二、分类与隐藏规则】\r\n";
        p += L"1. 100% 覆盖且互斥：清单中的每一个应用必须且只能出现在一个分组中（含 [Hidden]），不得遗漏，不得重复归类。\r\n";
        p += L"2. 逐字保留原名：每行只能写清单第一列的「原始应用名」，严禁翻译、缩写、删去版本号、改写大小写，也不要把 `|` 后面的进程名或目录抄进去。\r\n";
        p += L"3. [Hidden] 隐藏红线：\r\n";
        p += L"   - 应该放入 [Hidden]：卸载程序、帮助文档/手册、官网快捷方式、显卡/主板/外设的纯后台伴侣或配置服务、SDK/运行时组件、明显不会主动打开的冗余入口。\r\n";
        p += L"   - 绝对不要隐藏：任何正常软件、浏览器、聊天/办公/开发/影音工具、游戏本体与游戏平台、常用系统工具（设置、终端、计算器、记事本、画图、截图、任务管理器、资源管理器等）。\r\n\r\n";
        p += L"【三、输出格式（严格 INI 分组格式）】\r\n";
        p += L"[分组名]\r\n原始应用名1\r\n原始应用名2\r\n\r\n[Hidden]\r\n要隐藏的原始应用名\r\n\r\n";
        p += L"【四、交付方式（根据你的能力二选一）】\r\n";
        p += L"- 若你具备本地文件读写能力：请直接以 UTF-8（无 BOM）覆盖写入到：\r\n  ";
        p += targetFile.wstring() + L"\r\n";
        p += L"  写入前请自检：应用总数与下方清单完全一致、无重复行、无空名、无 `|` 残留。完成后只需向我汇报每个分组的应用数量以及放入 [Hidden] 的清单即可。\r\n";
        p += L"- 若你只有对话能力、无法写本地文件：请不要输出多余说明，仅输出一个完整的 ```ini 代码块，我将直接复制回 PrismDock 导入。\r\n\r\n";
        p += L"【五、当前应用清单（共 " + std::to_wstring(items.size()) +
             L" 项，格式：原始应用名 | 进程名 | 开始菜单目录）】\r\n";
    } else {
        p += L"You are a Windows desktop organization expert. Please design custom categories and classify every app in my PrismDock full-screen App Library.\r\n\r\n";
        p += L"[1. Category Design Principles (3-4 column square card grid)]\r\n";
        p += L"1. Tailor to my actual apps: Read the full app list below first and create custom category names that fit what is actually installed (e.g., AI Tools, Developer, Design, Productivity, Media, Games, Utilities) instead of forcing a rigid template.\r\n";
        p += L"2. Group count: Aim for 6-10 visible categories (ideally 7-9). Avoid tiny 1-2 app orphan categories; merge minor items into the closest group or place leftovers in Other.\r\n";
        p += L"3. Short, clean titles: Keep category names concise (1-2 short words, no emojis, numbering, or punctuation) so they never truncate under cards.\r\n";
        p += L"4. Order matters: List categories from highest daily usage to lowest (core groups first, Utilities near the end, Other second-to-last, [Hidden] last).\r\n\r\n";
        p += L"[2. Classification & Hiding Rules]\r\n";
        p += L"1. 100% coverage & mutually exclusive: Every app in the list below must appear in exactly one group (including [Hidden])—no omissions, no duplicates.\r\n";
        p += L"2. Verbatim app names: Each line must contain ONLY the exact first-column app name. Never translate, abbreviate, strip version numbers, change casing, or copy the `|` metadata.\r\n";
        p += L"3. [Hidden] guidelines:\r\n";
        p += L"   - Put in [Hidden]: uninstallers, manuals/docs, website links, GPU/motherboard/peripheral background companion services, SDK/runtime clutter, and redundant helper entries you would never launch manually.\r\n";
        p += L"   - Never hide: normal apps, browsers, chat/office/dev/media apps, games or launchers, or everyday Windows utilities (Settings, Terminal, Calculator, Notepad, Paint, Snipping Tool, Task Manager, Explorer).\r\n\r\n";
        p += L"[3. Strict INI Output Format]\r\n";
        p += L"[Category Name]\r\nExact App Name 1\r\nExact App Name 2\r\n\r\n[Hidden]\r\nExact Hidden App Name\r\n\r\n";
        p += L"[4. Delivery (choose based on your capabilities)]\r\n";
        p += L"- If you have local file write access: Write UTF-8 (no BOM) directly to:\r\n  ";
        p += targetFile.wstring() + L"\r\n";
        p += L"  Verify before finishing: total entries == list count below, no duplicates, no blank lines, no `|` leftovers. Then report only a brief count summary and which items were hidden.\r\n";
        p += L"- If you are chat-only without file access: Output ONLY a single ```ini code block with no extra commentary so I can paste it straight into PrismDock.\r\n\r\n";
        p += L"[5. Installed Apps (" + std::to_wstring(items.size()) +
             L" items, format: Exact App Name | Process | Start Menu Folder)]\r\n";
    }

    for (const auto& item : items) {
        p += item.displayName;
        if (!item.exeName.empty() || !item.startMenuFolder.empty()) {
            p += L" | ";
            p += item.exeName.empty() ? L"-" : item.exeName;
            p += L" | ";
            p += item.startMenuFolder.empty() ? L"-" : item.startMenuFolder;
        }
        p += L"\r\n";
    }
    return p;
}

} // namespace library_categories
