#include "panel.h"
#include "core/hotkey.h"
#include "prism_version.h"
#include <uxtheme.h>

namespace settings {
const wchar_t* Panel::subpageTitle(int sub) {
    switch (sub) {
    case SubEdge:
        return L"触边唤出与安全区";
    case SubFolders:
        return L"固定文件夹";
    case SubHover:
        return L"悬停与窗口预览";
    case SubShortcuts:
        return L"快捷键与快速启动";
    default:
        return L"";
    }
}

const wchar_t* Panel::resetLabel(Page page, int sub) {
    if (sub == SubEdge)
        return i18n::tr(L"重置触边唤出设置");
    if (sub == SubFolders)
        return i18n::tr(L"重置固定文件夹设置");
    if (sub == SubHover)
        return i18n::tr(L"重置悬停与预览设置");
    if (sub == SubShortcuts)
        return i18n::tr(L"重置快捷键设置");
    static constexpr const wchar_t* labels[] = {L"重置常规设置",       L"重置布局参数", L"重置外观参数",
                                                L"重置应用与文件设置", L"",             L"重置实验室设置",
                                                L"重置交互与快捷键设置", L""};
    static_assert(std::size(labels) == All);
    return *labels[page] ? i18n::tr(labels[page]) : L"";
}

void Panel::create(HWND h, int choice) {
    window = h;
    baseWidth = 860;
    baseHeight = 552;
    sheet = false;
    sheetId = 101;
    BufferedPaintInit();
    textTheme = OpenThemeData(h, L"Window");
    SetWindowTextW(h, i18n::tr(L"PrismDock 设置"));
    items = {{All, 80, Nav, 14, 91, 196, 42, L"常规"},
             {All, 81, Nav, 14, 134, 196, 42, L"布局与尺寸"},
             {All, 82, Nav, 14, 177, 196, 42, L"外观与材质"},
             {All, 83, Nav, 14, 220, 196, 42, L"应用与文件"},
             {All, 86, Nav, 14, 263, 196, 42, L"交互与快捷键"},
             {All, 85, Nav, 14, 306, 196, 42, L"实验室"},
             {All, 87, Nav, 14, 349, 196, 42, L"配置与备份"},
             {All, 84, Nav, 14, 488, 196, 42, L"关于与更新"},

             {General, 118, Label, 256, 78, 318, 36, L"语言"},
             {General, 19, Selector, 586, 79, 240, 34, L"语言"},
             {General, 110, Label, 256, 124, 318, 38, L"显示模式"},
             {General, 10, Selector, 586, 125, 240, 34, L"显示模式"},
             {General, 111, Label, 256, 172, 318, 36, L"显示器"},
             {General, 12, Selector, 586, 173, 240, 34, L"显示器"},
             {General, 220, Entry, 256, 234, 570, 56, L"触边唤出与安全区"},
             {General, 30, Toggle, 256, 316, 570, 36, L"交互动画"},
             {General, 31, Toggle, 256, 362, 570, 38, L"节能模式"},
             {General, 32, Toggle, 256, 424, 570, 38, L"开机自启动"},
             {General, 11, Toggle, 256, 78, 570, 38, L"触边唤出程序坞", SubEdge},
             {General, 162, Label, 256, 126, 318, 38, L"触边停留时间", SubEdge},
             {General, 163, Selector, 586, 127, 240, 34, L"触边停留时间", SubEdge},
             {General, 130, Label, 256, 174, 318, 38, L"唤出安全区", SubEdge},
             {General, 17, Slider, 586, 168, 240, 52, L"唤出安全区宽度", SubEdge},

             {Layout, 112, Label, 256, 81, 318, 34, L"停靠位置"},
             {Layout, 13, Selector, 586, 81, 240, 34, L"停靠位置"},
             {Layout, 35, Toggle, 256, 137, 570, 38, L"自动适配图标大小"},

             {Appearance, 180, Action, 256, 107, 135, 38, L"液态玻璃"},
             {Appearance, 181, Action, 401, 107, 135, 38, L"柔和磨砂"},
             {Appearance, 182, Action, 546, 107, 135, 38, L"极简半透"},
             {Appearance, 183, Action, 691, 107, 135, 38, L"高对比实色"},
             {Appearance, 114, Label, 256, 175, 318, 34, L"程序坞主题"},
             {Appearance, 14, Selector, 586, 175, 240, 34, L"程序坞主题"},
             {Appearance, 169, Toggle, 256, 396, 570, 38, L"图标映色"},
             {Appearance, 170, Toggle, 256, 442, 570, 38, L"1:1 实色图标自动圆角"},
             {Appearance, 113, Label, 256, 507, 318, 34, L"设置窗口主题"},
             {Appearance, 15, Selector, 586, 507, 240, 34, L"设置窗口主题"},
             {Appearance, 16, Toggle, 256, 555, 570, 38, L"亚克力背景"},

             {Apps, 115, Label, 256, 76, 112, 36, L"固定项"},
             {Apps, 45, Action, 376, 76, 142, 36, L"固定网页…"},
             {Apps, 38, Action, 526, 76, 146, 36, L"重置固定项"},
             {Apps, 37, Action, 680, 76, 146, 36, L"管理固定项…"},
             {Apps, 57, Toggle, 256, 122, 570, 38, L"放不下的固定项收进「更多」"},
             {Apps, 166, Toggle, 256, 170, 570, 38, L"锁定固定项位置"},
             {Apps, 221, Entry, 256, 234, 570, 56, L"固定文件夹"},
             {Apps, 116, Label, 256, 422, 390, 38, L"最近使用黑名单"},
             {Apps, 54, Action, 666, 423, 160, 36, L"管理黑名单…"},
             {Apps, 18, Toggle, 256, 484, 570, 38, L"精简图标右键菜单"},
             {Apps, 58, Toggle, 256, 546, 570, 36, L"拖入回收站前显示提示"},
             {Apps, 36, Toggle, 256, 592, 570, 38, L"隐藏桌面上的回收站"},
             {Apps, 210, Label, 256, 78, 318, 38, L"固定文件夹单击行为", SubFolders},
             {Apps, 211, Selector, 586, 79, 240, 34, L"固定文件夹单击行为", SubFolders},
             {Apps, 212, Label, 256, 126, 318, 38, L"打开入口位置", SubFolders},
             {Apps, 213, Selector, 586, 127, 240, 34, L"打开入口位置", SubFolders},
             {Apps, 214, Label, 256, 174, 318, 38, L"排序方式", SubFolders},
             {Apps, 215, Selector, 586, 175, 240, 34, L"排序方式", SubFolders},
             {Apps, 216, Label, 256, 222, 318, 38, L"最多显示项数", SubFolders},
             {Apps, 217, Selector, 586, 223, 240, 34, L"最多显示项数", SubFolders},

             {Interaction, 222, Entry, 256, 78, 570, 56, L"悬停与窗口预览"},
             {Interaction, 223, Entry, 256, 144, 570, 56, L"快捷键与快速启动"},
             {Interaction, 204, Label, 256, 258, 318, 36, L"单击已运行的单窗口应用"},
             {Interaction, 205, Selector, 586, 259, 240, 34, L"单击已运行的单窗口应用"},
             {Interaction, 202, Toggle, 256, 304, 570, 38, L"中键点击图标新开窗口"},
             {Interaction, 164, Toggle, 256, 352, 570, 38, L"滚轮切换窗口"},
             {Interaction, 165, Toggle, 256, 400, 570, 38, L"拖着文件悬停唤出应用"},
             {Interaction, 34, Toggle, 256, 78, 570, 36, L"悬停显示项目名称", SubHover},
             {Interaction, 200, Toggle, 256, 124, 570, 38, L"悬停显示窗口缩略图预览", SubHover},
             {Interaction, 160, Label, 256, 172, 318, 38, L"悬停预览延迟", SubHover},
             {Interaction, 161, Selector, 586, 173, 240, 34, L"悬停预览延迟", SubHover},
             {Interaction, 201, Toggle, 256, 220, 570, 36, L"悬停缩略图时临时透视窗口（Peek）", SubHover},
             {Interaction, 203, Toggle, 256, 266, 570, 36, L"中键点击预览缩略图关闭窗口", SubHover},
             {Interaction, 150, Action, 256, 106, 466, 54, L"点击录入快捷键", SubShortcuts},
             {Interaction, 153, Action, 734, 115, 92, 36, L"清除", SubShortcuts},
             {Interaction, 154, Label, 256, 164, 570, 26, L"", SubShortcuts},
             {Interaction, 151, Action, 356, 200, 148, 34, L"Copilot 键", SubShortcuts},
             {Interaction, 152, Action, 514, 200, 196, 34, L"Ctrl + Alt + 空格", SubShortcuts},
             {Interaction, 155, Toggle, 256, 248, 570, 38, L"数字键快速启动", SubShortcuts},

             {Lab, 59, Toggle, 256, 78, 570, 36, L"窗口收放动画（Genie Beta）"},
             {Lab, 168, Toggle, 256, 202, 570, 38, L"任务进度（Beta）"},
             {Lab, 218, Toggle, 256, 328, 570, 38, L"扇形多列网格（Beta）"},
             {Lab, 229, Label, 256, 374, 318, 36, L"多列展开列数"},
             {Lab, 230, Selector, 586, 375, 240, 34, L"多列展开列数"},
             {Lab, 231, Label, 256, 418, 318, 36, L"多列排列顺序"},
             {Lab, 232, Selector, 586, 419, 240, 34, L"多列排列顺序"},
             {Lab, 219, Toggle, 256, 508, 570, 38, L"App 资源库（Beta）"},
             {Lab, 228, Label, 256, 552, 570, 24, L""},
             {Lab, 225, Action, 256, 582, 182, 36, L"复制提示词"},
             {Lab, 226, Action, 450, 582, 182, 36, L"从剪贴板导入"},
             {Lab, 227, Action, 644, 582, 182, 36, L"恢复默认分类"},

             {Backup, 190, Label, 256, 81, 390, 42, L"备份当前配置"},
             {Backup, 191, Action, 658, 82, 168, 38, L"导出配置…"},
             {Backup, 192, Label, 256, 149, 390, 42, L"从备份恢复"},
             {Backup, 193, Action, 658, 150, 168, 38, L"导入配置…"},
             {Backup, 194, Label, 256, 217, 390, 42, L"配置文件位置"},
             {Backup, 195, Action, 658, 218, 168, 38, L"打开配置目录"},
             {Backup, 196, Label, 256, 272, 570, 28, L""},

             {About, 117, Label, 256, 150, 400, 36, L"当前版本"},
             {About, 94, Action, 666, 150, 160, 36, L"检查更新"},
             {About, 95, Action, 256, 426, 174, 36, L"查看发布说明"},
             {About, 96, Action, 442, 426, 156, 36, L"反馈问题"},
             {About, 97, Action, 610, 426, 148, 36, L"项目主页"},

             {All, 39, Action, 256, 492, 224, 38, L"重置常规设置"},
             {All, IDCANCEL, Action, 618, 492, 98, 38, L"取消"},
             {All, IDOK, Action, 726, 492, 100, 38, L"保存"}};
    static const wchar_t* names[] = {L"图标大小",     L"图标间距",        L"屏幕边距", L"不透明度",
                                     L"折射厚度",     L"磨砂半径",        L"着色强度", L"最近使用上限",
                                     L"文件与文件夹上限"};
    for (int i = 0; i < 9; i++) {
        static constexpr int rows[] = {200, 254, 308, 218, 262, 306, 350, 318, 368};
        int y = rows[i];
        int pageId = i < 3 ? Layout : i < 7 ? Appearance : Apps;
        items.push_back({pageId, 120 + i, Label, 256, y, 160, 38, names[i]});
        items.push_back({pageId, 20 + i, Slider, 422, y, 322, 36, names[i]});
        items.push_back({pageId, 60 + i, Number, 752, y + 8, 74, 21, L""});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        auto order = [](const Item& i) { return i.kind == Nav ? -1 : i.page; };
        if (order(a) != order(b)) return order(a) < order(b);
        return a.subpage == b.subpage ? a.y < b.y : a.subpage < b.subpage;
    });
    for (auto& it : items) {
        DWORD flags = WS_CHILD | WS_TABSTOP;
        LPCWSTR cls = L"BUTTON";
        switch (it.kind) {
        case Selector:
            cls = L"COMBOBOX";
            flags |= CBS_DROPDOWNLIST | WS_VSCROLL | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
            break;
        case Slider:
            cls = TRACKBAR_CLASSW;
            flags |= TBS_NOTICKS;
            break;
        case Toggle:
            flags |= BS_AUTOCHECKBOX;
            break;
        case Number:
            cls = L"EDIT";
            flags |= ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL;
            break;
        case Field:
            cls = L"EDIT";
            flags |= ES_AUTOHSCROLL;
            break;
        case List:
            cls = L"LISTBOX";
            flags |= LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL;
            break;
        case Label:
            cls = L"STATIC";
            flags = WS_CHILD | SS_NOPREFIX;
            break;
        default:
            flags |= it.id == IDOK ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON;
            break;
        }
        it.handle = CreateWindowExW(0, cls, *it.text ? i18n::tr(it.text) : L"", flags, 0, 0, 1, 1, h, HMENU(INT_PTR(it.id)),
                                    GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(it.handle, controlProc, it.id, DWORD_PTR(this));
    }
    SendMessageW(h, DM_SETDEFID, IDOK, 0);
    layout();
    applyStyle(choice);
    switchPage(General);
    SetDlgItemTextW(h, 117, i18n::fmt(L"当前版本  {0}", {version}).c_str());
    updateProgress = {};
    updateProgress.phase = UpdateProgress::Idle;
    updateProgress.headline = i18n::tr(L"手动检查更新");
    updateProgress.detail = i18n::tr(L"仅点击检查时连接 GitHub 正式版，确认后将按以下 5 个步骤完成安装。");
}
void Panel::createSheet(HWND h, int choice, int dialogId, bool editing, bool deferredSave) {
    window = h;
    sheet = true;
    sheetId = dialogId;
    BufferedPaintInit();
    textTheme = OpenThemeData(h, L"Window");
    if (dialogId == 105) {
        baseWidth = 480;
        baseHeight = 428;
        sheetTitle = i18n::tr(editing ? L"编辑网页" : L"固定网页");
        sheetSubtitle = i18n::tr(deferredSave ? L"添加后将在主设置点击「保存」时写入配置"
                                              : L"在程序坞中固定常用网站，点击后用默认浏览器打开");
        SetWindowTextW(h, sheetTitle.c_str());
        items = {{All, 140, Label, 24, 148, 432, 20, L"网址"},
                 {All, 44, Field, 24, 172, 432, 34, L""},
                 {All, 141, Label, 24, 228, 432, 20, L"名称"},
                 {All, 40, Field, 24, 252, 432, 34, L""},
                 {All, 142, Label, 24, 296, 432, 20, L"图标（可选）"},
                 {All, 41, Field, 24, 320, 330, 34, L""},
                 {All, 42, Action, 362, 320, 94, 34, L"浏览…"},
                 {All, 43, Action, 24, 376, 134, 36, L"恢复默认"},
                 {All, IDCANCEL, Action, 262, 376, 92, 36, L"取消"},
                 {All, IDOK, Action, 364, 376, 92, 36, deferredSave ? L"添加" : L"保存"}};
    } else if (dialogId == 103) {
        baseWidth = 660;
        baseHeight = 560;
        sheetTitle = i18n::tr(L"管理固定项");
        sheetSubtitle = i18n::tr(L"勾选要固定的应用与网页。点击已勾选项右侧的「编辑」可修改项目。");
        emptyText = i18n::tr(L"没有匹配的固定项或应用");
        SetWindowTextW(h, sheetTitle.c_str());
        items = {{All, 51, Field, 24, 78, 312, 34, L""},
                 {All, 52, Toggle, 348, 78, 136, 34, L"显示全部"},
                 {All, 58, Action, 494, 78, 142, 34, L"固定网页…"},
                 {All, 50, List, 24, 124, 612, 360, L""},
                 {All, 53, Label, 24, 508, 340, 36, L""},
                 {All, IDCANCEL, Action, 444, 508, 92, 36, L"取消"},
                 {All, IDOK, Action, 544, 508, 92, 36, L"确定"}};
    } else if (dialogId == 104) {
        baseWidth = 580;
        baseHeight = 460;
        sheetTitle = i18n::tr(L"最近使用黑名单");
        sheetSubtitle = i18n::tr(L"以下程序不会出现在程序坞的「最近使用」区域，不影响已固定项");
        emptyText = i18n::tr(L"暂无黑名单项目，点击下方「添加程序…」排除不需要记录的应用");
        SetWindowTextW(h, sheetTitle.c_str());
        items = {{All, 55, List, 24, 78, 532, 306, L""},
                 {All, 56, Action, 24, 408, 134, 36, L"添加程序…"},
                 {All, 57, Action, 168, 408, 94, 36, L"移除"},
                 {All, IDCANCEL, Action, 362, 408, 92, 36, L"取消"},
                 {All, IDOK, Action, 464, 408, 92, 36, L"确定"}};
    } else {
        baseWidth = 500;
        baseHeight = 404;
        sheetTitle = i18n::tr(L"编辑项目");
        sheetSubtitle = i18n::tr(L"自定义该固定项在程序坞中显示的名称与图标");
        SetWindowTextW(h, sheetTitle.c_str());
        items = {{All, 141, Label, 24, 148, 452, 20, L"名称"},
                 {All, 40, Field, 24, 172, 452, 34, L""},
                 {All, 142, Label, 24, 220, 452, 20, L"图标（可选）"},
                 {All, 41, Field, 24, 244, 350, 34, L""},
                 {All, 42, Action, 382, 244, 94, 34, L"浏览…"},
                 {All, 171, Action, 24, 294, 184, 34, L"展开高级设置"},
                 {All, 172, Label, 24, 340, 452, 20, L"目标路径"},
                 {All, 175, Field, 24, 364, 350, 34, L""},
                 {All, 178, Action, 382, 364, 94, 34, L"浏览…"},
                 {All, 173, Label, 24, 420, 452, 20, L"启动参数（可选）"},
                 {All, 176, Field, 24, 444, 452, 34, L""},
                 {All, 174, Label, 24, 500, 452, 20, L"工作目录（可选）"},
                 {All, 177, Field, 24, 524, 350, 34, L""},
                 {All, 179, Action, 382, 524, 94, 34, L"浏览…"},
                 {All, 43, Action, 24, 352, 184, 36, L"清除名称与图标"},
                 {All, IDCANCEL, Action, 282, 352, 92, 36, L"取消"},
                 {All, IDOK, Action, 384, 352, 92, 36, L"保存"}};
    }
    for (auto& it : items) {
        DWORD flags = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
        LPCWSTR cls = L"BUTTON";
        if (it.kind == Field) {
            cls = L"EDIT";
            flags |= ES_AUTOHSCROLL;
        } else if (it.kind == Toggle) {
            flags |= BS_AUTOCHECKBOX;
        } else if (it.kind == List) {
            cls = L"LISTBOX";
            flags |= LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL;
            if (it.id == 50)
                flags |= LBS_MULTIPLESEL;
        } else if (it.kind == Label) {
            cls = L"STATIC";
            flags = WS_CHILD | WS_VISIBLE | SS_NOPREFIX;
        } else {
            flags |= it.id == IDOK ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON;
        }
        if (!showsSheetItem(it.id))
            flags &= ~WS_VISIBLE;
        it.handle = CreateWindowExW(0, cls, *it.text ? i18n::tr(it.text) : L"", flags, 0, 0, 1, 1, h, HMENU(INT_PTR(it.id)),
                                    GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(it.handle, controlProc, it.id, DWORD_PTR(this));
    }
    SendMessageW(h, DM_SETDEFID, IDOK, 0);
    layout();
    applyStyle(choice);
}
void Panel::createConfirm(HWND h, int choice, const wstring& title, const wstring& message,
                          const wstring& okLabel, const wstring& cancelLabel, bool warning,
                          bool defaultCancel) {
    window = h;
    sheet = true;
    sheetId = 106;
    warningSheet = warning;
    baseWidth = 480;
    baseHeight = 224;
    sheetTitle = title;
    sheetBody = message;
    BufferedPaintInit();
    textTheme = OpenThemeData(h, L"Window");
    SetWindowTextW(h, title.c_str());
    auto btnWidth = [](const wstring& label) {
        int units = 0;
        for (wchar_t ch : label)
            units += ch > 0x7f ? 14 : 8;
        return std::clamp(units + 36, 92, 170);
    };
    int okW = btnWidth(okLabel);
    int okX = baseWidth - 24 - okW;
    if (!cancelLabel.empty()) {
        int cancelW = btnWidth(cancelLabel);
        items.push_back({All, IDCANCEL, Action, okX - 10 - cancelW, 172, cancelW, 36, cancelLabel.c_str()});
    }
    items.push_back({All, IDOK, Action, okX, 172, okW, 36, okLabel.c_str()});
    int defId = (!cancelLabel.empty() && defaultCancel) ? IDCANCEL : IDOK;
    for (auto& it : items) {
        DWORD flags = WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                      (it.id == defId ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
        it.handle = CreateWindowExW(0, L"BUTTON", it.text, flags, 0, 0, 1, 1, h, HMENU(INT_PTR(it.id)),
                                    GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(it.handle, controlProc, it.id, DWORD_PTR(this));
    }
    SendMessageW(h, DM_SETDEFID, defId, 0);
    layout();
    applyStyle(choice);
}
bool confirm(HWND owner, int style, const wstring& title, const wstring& message, const wstring& okLabel,
             const wstring& cancelLabel, bool warning, bool defaultCancel) {
    struct State {
        int style;
        wstring title, message, okLabel, cancelLabel;
        bool warning, defaultCancel;
        Panel panel;
    } state{style, title, message, okLabel, cancelLabel, warning, defaultCancel};
    auto proc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> INT_PTR {
        if (m == WM_INITDIALOG) {
            SetWindowLongPtrW(h, DWLP_USER, l);
            auto* s = reinterpret_cast<State*>(l);
            s->panel.createConfirm(h, s->style, s->title, s->message, s->okLabel, s->cancelLabel, s->warning,
                                   s->defaultCancel);
            int defId = (!s->cancelLabel.empty() && s->defaultCancel) ? IDCANCEL : IDOK;
            SetFocus(GetDlgItem(h, defId));
            return FALSE;
        }
        auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(h, DWLP_USER));
        if (!s)
            return FALSE;
        if (s->panel.handle(m, w, l))
            return TRUE;
        if (m == WM_CLOSE) {
            EndDialog(h, IDCANCEL);
            return TRUE;
        }
        if (m == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)) {
            EndDialog(h, LOWORD(w));
            return TRUE;
        }
        return FALSE;
    };
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(106), owner, proc, LPARAM(&state)) ==
           IDOK;
}
void Panel::freeFonts() {
    for (HFONT f : {body, small, strong, heading, symbols})
        if (f)
            DeleteObject(f);
    body = small = strong = heading = symbols = nullptr;
    if (logo) {
        DestroyIcon(logo);
        logo = nullptr;
    }
}
void Panel::freePreview() {
    if (previewIcon) {
        DestroyIcon(previewIcon);
        previewIcon = nullptr;
    }
}
Panel::~Panel() {
    if (window)
        KillTimer(window, updatePollTimer);
    if (install && updateProgress.phase == UpdateProgress::Failed && !install->statusFile.empty())
        DeleteFileW(install->statusFile.c_str());
    freePreview();
    if (textTheme)
        CloseThemeData(textTheme);
    if (window) {
        freeFonts();
        BufferedPaintUnInit();
    }
}
void Panel::layout() {
    dpi = GetDpiForWindow(window);
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &m);
    auto r = m.rcWork;
    RECT frame{};
    AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongPtrW(window, GWL_STYLE)), FALSE,
                             DWORD(GetWindowLongPtrW(window, GWL_EXSTYLE)), dpi);
    int dx = frame.right - frame.left, dy = frame.bottom - frame.top;
    scale = std::min({dpi / 96., double(r.right - r.left - dx - 16) / baseWidth,
                      double(r.bottom - r.top - dy - 16) / baseHeight});
    int w = px(baseWidth) + dx, h = px(baseHeight) + dy;
    RECT prev{};
    GetWindowRect(window, &prev);
    int x = body ? prev.left : (r.left + r.right - w) / 2, y = body ? prev.top : (r.top + r.bottom - h) / 2;
    SetWindowPos(window, nullptr, std::clamp(x, int(r.left), int(r.right) - w),
                 std::clamp(y, int(r.top), int(r.bottom) - h), w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    freeFonts();
    auto font = [&](int size, int weight, const wchar_t* face = i18n::fontFace()) {
        return CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                           DEFAULT_PITCH, face);
    };
    body = font(14, FW_NORMAL);
    small = font(12, FW_NORMAL);
    strong = font(15, FW_SEMIBOLD);
    heading = font(sheet ? 20 : 24, FW_SEMIBOLD);
    symbols = surface::symbols(px(18));
    logo = HICON(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, px(48), px(48), 0));
    SendMessageW(window, WM_SETICON, ICON_SMALL, LPARAM(logo));
    for (auto& it : items) {
        SendMessageW(it.handle, WM_SETFONT, WPARAM(body), FALSE);
        auto a = area(it.x, it.y, it.w, it.h);
        if (it.kind == Selector) {
            SendMessageW(it.handle, CB_SETITEMHEIGHT, -1, px(it.h) - 6);
            SendMessageW(it.handle, CB_SETITEMHEIGHT, 0, px(32));
        }
        if (it.kind == Field) {
            int padX = px(10);
            int editH = std::min(int(a.bottom - a.top) - px(6), px(20));
            int top = (a.top + a.bottom - editH) / 2;
            SetWindowPos(it.handle, nullptr, a.left + padX, top,
                         std::max(1, int(a.right - a.left) - 2 * padX), std::max(1, editH),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            continue;
        }
        if (it.kind == List) {
            int pad = px(4);
            SendMessageW(it.handle, LB_SETITEMHEIGHT, 0, listRowHeight());
            SetWindowPos(it.handle, nullptr, a.left + pad, a.top + pad,
                         std::max(1, int(a.right - a.left) - 2 * pad),
                         std::max(1, int(a.bottom - a.top) - 2 * pad), SWP_NOZORDER | SWP_NOACTIVATE);
            continue;
        }
        SetWindowPos(it.handle, nullptr, a.left, a.top, a.right - a.left,
                     it.kind == Selector ? px(250) : a.bottom - a.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
bool Panel::motionEnabled() const {
    return !reduceMotion && (sheet || IsDlgButtonChecked(window, 30));
}
void Panel::shiftPage(int offset) {
    pageShift = offset;
    int shift = pageOffset();
    auto batch = BeginDeferWindowPos(int(items.size()));
    for (auto& item : items)
        if (itemActive(item) && batch)
            batch = DeferWindowPos(batch, item.handle, nullptr, px(item.x), px(item.y) + shift, 0, 0,
                                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (batch)
        EndDeferWindowPos(batch);
    auto view = viewport();
    for (auto& item : items) {
        if (!itemActive(item))
            continue;
        RECT bounds{}, visible{};
        GetWindowRect(item.handle, &bounds);
        int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
        int y = px(item.y) + shift;
        bounds = {0, 0, w, h};
        RECT clip{0, view.top - y, w, view.bottom - y};
        IntersectRect(&visible, &bounds, &clip);
        bool clipped = !EqualRect(&bounds, &visible);
        if (item.clipped != clipped || (clipped && !EqualRect(&visible, &item.visible))) {
            auto region = clipped ? CreateRectRgnIndirect(&visible) : nullptr;
            if (!SetWindowRgn(item.handle, region, TRUE) && region)
                DeleteObject(region);
            item.clipped = clipped;
            item.visible = visible;
        }
    }
}
RECT Panel::scrollThumb() const {
    auto track = scrollTrack();
    int height = track.bottom - track.top;
    int view = contentBottom - contentTop;
    int thumb = std::max(px(32), MulDiv(height, view, view + scrollLimit));
    track.top += scrollLimit ? int(std::round((height - thumb) * scrollOffset / scrollLimit)) : 0;
    track.bottom = track.top + thumb;
    return track;
}
void Panel::scrollTo(double offset, bool immediate) {
    int slot = scrollSlot(page, subpage);
    scrollTargets[slot] = std::clamp(offset, 0., double(scrollLimit));
    if (scrollOffset == scrollTargets[slot])
        return;
    if (!immediate && motionEnabled()) {
        startMotion();
        return;
    }
    scrollOffset = scrollTargets[slot];
    shiftPage(pageShift);
    auto r = area(railWidth + 2, contentTop, baseWidth - railWidth - 2, contentBottom - contentTop);
    InvalidateRect(window, &r, FALSE);
}
bool Panel::scrollWheel(WPARAM w, LPARAM l) {
    if (sheet)
        return false;
    POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    ScreenToClient(window, &pt);
    auto view = viewport();
    view.right = px(baseWidth);
    if (!PtInRect(&view, pt))
        return false;
    UINT lines = 3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    int step = lines == WHEEL_PAGESCROLL ? contentBottom - contentTop - 36 : int(lines) * 18;
    int slot = scrollSlot(page, subpage);
    scrollTo(scrollTargets[slot] - double(GET_WHEEL_DELTA_WPARAM(w)) * step / WHEEL_DELTA);
    return true;
}
void Panel::revealItem(const Item& item) {
    if (!itemActive(item) || !scrollLimit)
        return;
    double y = item.y - scrollOffset + pageShift / scale;
    if (y < contentTop)
        scrollTo(item.y - contentTop, true);
    else if (y + item.h > contentBottom)
        scrollTo(item.y + item.h - contentBottom, true);
}
void Panel::switchPage(Page next, int nextSub) {
    bool sameTab = (next == page);
    bool subChanged = (nextSub != subpage);
    navStart = navY;
    for (const auto& item : items)
        if (item.id == 80 + next)
            navGoal = item.y;
    if (!motionEnabled())
        direction = 0;
    else if (!sameTab)
        direction = navGoal > navStart ? 1 : -1;
    else if (subChanged)
        direction = nextSub != Root ? 1 : -1;
    else
        direction = 0;
    if (!direction || sameTab)
        navY = navGoal;
    transitionStart = seconds();
    if (thumbDrag)
        ReleaseCapture();
    thumbHover = false;
    thumbMotion = 0;
    backHover = false;
    parentCrumbHover = false;
    if (recording)
        setShortcut(binding);
    page = next;
    subpage = nextSub;
    int contentEnd = 0;
    for (const auto& item : items)
        if (itemActive(item))
            contentEnd = std::max(contentEnd, item.y + item.h);
    // Include static bottom text painted by drawPage() (e.g. keyboard quick-reference rows & Lab hints).
    if (page == Interaction && subpage == SubShortcuts)
        contentEnd = std::max(contentEnd, 462);
    if (page == Lab && subpage == Root)
        contentEnd = std::max(contentEnd, 654);
    scrollLimit = std::max(0, contentEnd - contentBottom);
    if (scrollLimit)
        scrollLimit += 12;
    int slot = scrollSlot(page, subpage);
    scrollOffset = scrollTargets[slot] = std::min(scrollTargets[slot], double(scrollLimit));
    if (direction || (page == About && updateAnimating()))
        startMotion();
    shiftPage(direction * px(11));
    for (auto& item : items) {
        bool show = (item.page == All || itemActive(item));
        if (item.id == 39) {
            auto label = resetLabel(page, subpage);
            SetWindowTextW(item.handle, label);
            show = *label != L'\0';
        }
        if (item.kind == Nav && (!direction || sameTab))
            item.mark = item.id == 80 + page;
        ShowWindow(item.handle, show ? SW_SHOWNA : SW_HIDE);
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
bool Panel::goBack() {
    if (sheet || subpage == Root)
        return false;
    switchPage(page, Root);
    return true;
}
void Panel::setEntrySummary(int id, const wstring& text) {
    auto it = entrySummaries.find(id);
    if (it != entrySummaries.end() && it->second == text)
        return;
    entrySummaries[id] = text;
    if (window && !sheet) {
        if (HWND ctrl = GetDlgItem(window, id))
            InvalidateRect(ctrl, nullptr, FALSE);
    }
}
void Panel::applyStyle(int next) {
    style = next;
    int effective = initialAppearance(next);
    transparent = surface::setBackdrop(window, effective);
    colors = surface::palette(effective, transparent);
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    reduceMotion = !animations;
    for (auto& item : items) {
        if (item.kind == Selector) {
            COMBOBOXINFO b{sizeof b};
            if (GetComboBoxInfo(item.handle, &b))
                SetWindowTheme(b.hwndList, colors.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        } else if (item.kind == Field || item.kind == List) {
            SetWindowTheme(item.handle, colors.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        }
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
}
void Panel::retranslate() {
    if (!window || sheet)
        return;
    SetWindowTextW(window, i18n::tr(L"PrismDock 设置"));
    for (auto& it : items) {
        if (it.kind == Number || it.kind == Field || it.kind == List || it.kind == Selector || !*it.text)
            continue;
        if (it.id == 39 || it.id == 115 || it.id == 117 || it.id == 150 || it.id == 154 || it.id == 196)
            continue;
        SetWindowTextW(it.handle, i18n::tr(it.text));
    }
    SetDlgItemTextW(window, 39, resetLabel(page, subpage));
    SetDlgItemTextW(window, 117, i18n::fmt(L"当前版本  {0}", {version}).c_str());
    setShortcut(binding);
    if (updateProgress.phase == UpdateProgress::Idle) {
        updateProgress.headline = i18n::tr(L"手动检查更新");
        updateProgress.detail = i18n::tr(L"仅点击检查时连接 GitHub 正式版，确认后将按以下 5 个步骤完成安装。");
        SetDlgItemTextW(window, 94, i18n::tr(L"检查更新"));
    }
    layout();
    shiftPage(pageShift);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void Panel::setPins(size_t count) {
    SetDlgItemTextW(window, 115, i18n::fmt(L"固定项   {0}", {std::to_wstring(count)}).c_str());
}
void Panel::setDirty(bool value) {
    if (dirty == value)
        return;
    dirty = value;
    if (window && !sheet) {
        auto r = area(484, 492, 128, 38);
        InvalidateRect(window, &r, FALSE);
    }
}
void Panel::setPreview(HICON icon, const wstring& title, const wstring& detail) {
    freePreview();
    if (icon)
        previewIcon = CopyIcon(icon);
    previewTitle = title;
    previewDetail = detail;
    if (window && sheet && (sheetId == 102 || sheetId == 105)) {
        auto r = area(24, 74, baseWidth - 48, 60);
        InvalidateRect(window, &r, FALSE);
    }
}
void Panel::showAdvanced(bool expanded) {
    if (advanced == expanded)
        return;
    advanced = expanded;
    constexpr int height = 232;
    baseHeight += advanced ? height : -height;
    for (auto& item : items)
        if (item.id == 43 || item.id == IDOK || item.id == IDCANCEL)
            item.y += advanced ? height : -height;
    SetDlgItemTextW(window, 171, i18n::tr(advanced ? L"收起高级设置" : L"展开高级设置"));
    layout();
    for (const auto& item : items)
        ShowWindow(item.handle, showsSheetItem(item.id) ? SW_SHOWNA : SW_HIDE);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void Panel::setError(int fieldId, const wstring& message) {
    if (errorField == fieldId && errorText == message)
        return;
    errorField = fieldId;
    errorText = message;
    if (window && sheet)
        InvalidateRect(window, nullptr, FALSE);
}
void Panel::setEmptyText(const wstring& text) {
    if (emptyText == text)
        return;
    emptyText = text;
    for (const auto& it : items)
        if (it.kind == List)
            InvalidateRect(it.handle, nullptr, FALSE);
}
void Panel::note(const wstring& text) {
    status = text;
    auto r = area(12, 429, railWidth - 20, 54);
    InvalidateRect(window, &r, FALSE);
}
bool Panel::updateAnimating() const {
    return updateProgress.phase == UpdateProgress::Checking ||
           updateProgress.phase == UpdateProgress::Running;
}
void Panel::invalidateUpdateCard() {
    if (window && !sheet && page == About) {
        auto r = area(contentLeft - 4, 192, contentWidth + 8, 224);
        InvalidateRect(window, &r, FALSE);
    }
}
void Panel::pollUpdate() {
    if (!install) {
        KillTimer(window, updatePollTimer);
        return;
    }
    bool changed = readUpdateProgress(install->statusFile, updateProgress);
    if (updateProgress.phase == UpdateProgress::Failed) {
        KillTimer(window, updatePollTimer);
        EnableWindow(GetDlgItem(window, 94), TRUE);
        SetDlgItemTextW(window, 94, i18n::tr(L"重试更新"));
        if (page != About)
            note(i18n::tr(L"更新失败，请查看「关于与更新」"));
        DeleteFileW(install->statusFile.c_str());
        install.reset();
        invalidateUpdateCard();
        return;
    }
    if (install->exited()) {
        readUpdateProgress(install->statusFile, updateProgress);
        KillTimer(window, updatePollTimer);
        if (updateProgress.phase != UpdateProgress::Failed) {
            updateProgress.phase = UpdateProgress::Failed;
            int step = std::clamp(updateProgress.currentStep, 0, UpdateProgress::stepCount - 1);
            updateProgress.steps[step] = UpdateProgress::Error;
            updateProgress.headline = i18n::tr(L"更新未完成");
            updateProgress.detail = i18n::tr(L"更新程序已提前退出，请重试或前往发布页手动下载。");
            updateProgress.stepDetails[step] = updateProgress.detail;
        }
        EnableWindow(GetDlgItem(window, 94), TRUE);
        SetDlgItemTextW(window, 94, i18n::tr(L"重试更新"));
        if (page != About)
            note(i18n::tr(L"更新失败，请查看「关于与更新」"));
        DeleteFileW(install->statusFile.c_str());
        install.reset();
        invalidateUpdateCard();
        return;
    }
    if (changed) {
        startMotion();
        invalidateUpdateCard();
    }
}
void Panel::change(int id) {
    if (id >= 80 && id < 80 + All)
        switchPage(Page(id - 80), Root);
    else if (id == 220)
        switchPage(General, SubEdge);
    else if (id == 221)
        switchPage(Apps, SubFolders);
    else if (id == 222)
        switchPage(Interaction, SubHover);
    else if (id == 223)
        switchPage(Interaction, SubShortcuts);
    else if (id == 94) {
        if ((update && update->running) || updateProgress.phase == UpdateProgress::Running)
            return;
        if (update && update->latest && *update->latest > parseVersion(version).value()) {
            if (dirty) {
                confirm(window, style, i18n::tr(L"请先保存设置"),
                        i18n::tr(L"当前有未保存的设置更改。请先点击右下角「保存」，再安装更新，以免丢失修改。"),
                        i18n::tr(L"知道了"), L"", true, false);
                return;
            }
            auto verTag = L"v" + formatVersion(*update->latest);
            auto prompt = i18n::fmt(
                L"准备下载并安装 PrismDock {0}。\n将依次执行：获取校验清单、下载更新包、校验 SHA-256、解压核验，并安全重启替换程序。",
                {verTag});
            if (confirm(window, style, i18n::tr(L"确认安装更新"), prompt, i18n::tr(L"开始更新"), i18n::tr(L"取消"), false, true)) {
                if (install && !install->statusFile.empty())
                    DeleteFileW(install->statusFile.c_str());
                install = UpdateInstall::start(GetWindow(window, GW_OWNER), window, *update->latest);
                if (install) {
                    updateProgress = {};
                    updateProgress.phase = UpdateProgress::Running;
                    updateProgress.target = *update->latest;
                    updateProgress.currentStep = 0;
                    updateProgress.steps[0] = UpdateProgress::Active;
                    updateProgress.percent = -1;
                    updateProgress.headline = i18n::fmt(L"正在更新至 PrismDock{0}（第 {1} / {2} 步）",
                                                        {L" " + verTag, L"1", std::to_wstring(UpdateProgress::stepCount)});
                    updateProgress.detail = i18n::tr(L"正在启动更新程序并准备获取校验清单…");
                    updateProgress.stepDetails[0] = i18n::tr(L"正在启动更新程序…");
                    updateBarValue = 0.f;
                    SetDlgItemTextW(window, 94, i18n::tr(L"正在更新…"));
                    EnableWindow(GetDlgItem(window, 94), FALSE);
                    SetTimer(window, updatePollTimer, 120, nullptr);
                    startMotion();
                    invalidateUpdateCard();
                } else {
                    updateProgress.phase = UpdateProgress::Failed;
                    updateProgress.headline = i18n::tr(L"无法启动更新程序");
                    updateProgress.detail = i18n::tr(L"无法启动更新程序，请重试或打开发布说明手动下载。");
                    SetDlgItemTextW(window, 94, i18n::tr(L"重试更新"));
                    invalidateUpdateCard();
                }
            }
            return;
        }
        updateProgress = {};
        updateProgress.phase = UpdateProgress::Checking;
        updateProgress.headline = i18n::tr(L"正在检查更新…");
        updateProgress.detail = i18n::tr(L"正在连接 GitHub 获取最新正式版信息…");
        updateBarValue = 0.f;
        SetDlgItemTextW(window, 94, i18n::tr(L"正在检查…"));
        EnableWindow(GetDlgItem(window, 94), FALSE);
        update = UpdateCheck::start(window);
        startMotion();
        invalidateUpdateCard();
    } else if (id >= 95 && id <= 97) {
        const wchar_t* url = id == 95   ? latestUrl
                             : id == 96 ? L"https://github.com/Qrzzzz/PrismDock/issues"
                                        : L"https://github.com/Qrzzzz/PrismDock";
        if (INT_PTR(ShellExecuteW(window, L"open", url, nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
            updateProgress.detail = i18n::tr(L"无法打开浏览器，请检查默认浏览器设置。");
            invalidateUpdateCard();
        }
    }
}
void Panel::checkResult() {
    EnableWindow(GetDlgItem(window, 94), TRUE);
    SetDlgItemTextW(window, 94, i18n::tr(L"再次检查"));
    updateProgress = {};
    if (!update->latest) {
        updateProgress.phase = UpdateProgress::CheckFailed;
        updateProgress.headline = i18n::tr(L"检查更新失败");
        updateProgress.detail = i18n::tr(L"无法连接 GitHub，请检查网络后重试，或点击下方查看发布说明。");
    } else {
        auto local = parseVersion(version).value();
        auto tag = L"v" + formatVersion(*update->latest);
        updateProgress.target = *update->latest;
        if (*update->latest > local) {
            updateProgress.phase = UpdateProgress::Available;
            updateProgress.headline = i18n::fmt(L"发现新版本 PrismDock {0}", {tag});
            updateProgress.detail = i18n::tr(L"点击上方「安装更新…」后，将按以下步骤下载、校验并重启。");
            SetDlgItemTextW(window, 94, i18n::tr(L"安装更新…"));
        } else if (*update->latest == local) {
            updateProgress.phase = UpdateProgress::UpToDate;
            updateProgress.headline = i18n::fmt(L"已是最新正式版 {0}", {tag});
            updateProgress.detail = i18n::tr(L"当前版本与 GitHub 最新正式版一致，无需更新。");
        } else {
            updateProgress.phase = UpdateProgress::Ahead;
            updateProgress.headline = i18n::fmt(L"当前构建领先于正式版 {0}", {tag});
            updateProgress.detail = i18n::tr(L"你正在使用较新的开发或预览构建版本。");
        }
    }
    invalidateUpdateCard();
}
void Panel::bindingHint(const wchar_t* hint) {
    SetDlgItemTextW(window, 154, hint);
}
void Panel::setShortcut(int value) {
    recording = false;
    binding = hotkey::chord(value);
    SetDlgItemTextW(window, 150, hotkey::name(binding).c_str());
    EnableWindow(GetDlgItem(window, 153), binding != 0);
    EnableWindow(GetDlgItem(window, 155), binding != 0);
    for (int id : {150, 151, 152})
        InvalidateRect(GetDlgItem(window, id), nullptr, FALSE);
    bindingHint(i18n::tr(binding == hotkey::copilot ? L"启用后接管 Win + Shift + F23，清除后恢复系统操作。"
                         : binding                  ? L"点击上方按键重新录入，保存后生效。"
                                                    : L"当前未启用。按下自定义组合键，或选择下方预设。"));
}
void Panel::acceptBinding(int value) {
    UINT key = value & 255, mods = value >> 8;
    if (key == VK_ESCAPE) {
        setShortcut(binding);
        return;
    }
    if (key == VK_BACK || key == VK_DELETE) {
        setShortcut(0);
        return;
    }
    if ((!(mods & (MOD_CONTROL | MOD_ALT | MOD_WIN)) && (key < VK_F1 || key > VK_F24)) || key == VK_PACKET ||
        key == VK_PROCESSKEY || ((key < VK_F1 || key > VK_F24) && !MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX))) {
        bindingHint(i18n::tr(L"请配合 Ctrl、Alt 或 Win 使用，也可以单独按功能键。"));
        return;
    }
    if (value != hotkey::copilot) {
        if (key == VK_F12 || key == VK_SNAPSHOT || (key == 'S' && mods == (MOD_WIN | MOD_SHIFT)) ||
            (key == VK_TAB && (mods & MOD_ALT)) || (key == 'L' && (mods & MOD_WIN)) ||
            !RegisterHotKey(window, 150, mods, key)) {
            bindingHint(i18n::tr(L"组合键已占用或由系统保留，请换一组。"));
            return;
        }
        UnregisterHotKey(window, 150);
    }
    setShortcut(value);
}
bool Panel::handle(UINT message, WPARAM w, LPARAM l) {
    if (!window)
        return false;
    if (recording && ((message == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
                      (message == WM_COMMAND && LOWORD(w) != 150 && HIWORD(w) == BN_CLICKED)))
        setShortcut(binding);
    switch (message) {
    case captureKey:
        if (recording)
            acceptBinding(int(w));
        return true;
    case WM_ERASEBKGND:
        return true;
    case WM_PAINT:
        paint(window, nullptr);
        return true;
    case WM_PRINTCLIENT:
        paint(window, nullptr, HDC(w));
        return true;
    case WM_MOUSEWHEEL:
        return scrollWheel(w, l);
    case WM_SETCURSOR:
        if (!sheet && subpage != Root && LOWORD(l) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(window, &pt);
            if (PtInRect(&backRect, pt) || PtInRect(&parentCrumbRect, pt)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return true;
            }
        }
        break;
    case WM_XBUTTONUP:
        if (!sheet && GET_XBUTTON_WPARAM(w) == XBUTTON1 && goBack())
            return true;
        break;
    case WM_SYSKEYDOWN:
        if (!sheet && w == VK_LEFT && goBack())
            return true;
        break;
    case WM_MOUSEMOVE:
        if (!sheet && subpage != Root) {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            bool bh = PtInRect(&backRect, pt);
            bool ph = PtInRect(&parentCrumbRect, pt);
            if (bh != backHover || ph != parentCrumbHover) {
                backHover = bh;
                parentCrumbHover = ph;
                if (bh || ph) {
                    TRACKMOUSEEVENT event{sizeof event, TME_LEAVE, window, 0};
                    TrackMouseEvent(&event);
                }
                auto header = area(contentLeft - 6, 14, contentWidth + 12, 48);
                InvalidateRect(window, &header, FALSE);
            }
        }
        if (!sheet && scrollLimit) {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            auto track = scrollTrack();
            if (thumbDrag) {
                auto thumb = scrollThumb();
                int travel = track.bottom - track.top - (thumb.bottom - thumb.top);
                if (travel > 0)
                    scrollTo(double(pt.y - track.top - thumbGrab) * scrollLimit / travel, true);
                return true;
            }
            bool hover = PtInRect(&track, pt);
            if (hover != thumbHover) {
                thumbHover = hover;
                if (hover) {
                    TRACKMOUSEEVENT event{sizeof event, TME_LEAVE, window, 0};
                    TrackMouseEvent(&event);
                }
                startMotion();
            }
        }
        break;
    case WM_MOUSELEAVE:
        thumbHover = false;
        if (backHover || parentCrumbHover) {
            backHover = parentCrumbHover = false;
            auto header = area(contentLeft - 6, 14, contentWidth + 12, 48);
            InvalidateRect(window, &header, FALSE);
        }
        startMotion();
        break;
    case WM_LBUTTONUP:
        if (thumbDrag) {
            ReleaseCapture();
            return true;
        }
        break;
    case WM_CANCELMODE:
        if (thumbDrag)
            ReleaseCapture();
        break;
    case WM_CAPTURECHANGED:
        if (std::exchange(thumbDrag, false)) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(window, &pt);
            auto track = scrollTrack();
            thumbHover = PtInRect(&track, pt);
            startMotion();
        }
        break;
    case WM_LBUTTONDOWN:
        if (sheet) {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            for (const auto& it : items) {
                if (it.kind != Field || !showsSheetItem(it.id))
                    continue;
                auto box = area(it.x, it.y, it.w, it.h);
                if (PtInRect(&box, pt)) {
                    SetFocus(it.handle);
                    return true;
                }
            }
        } else {
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (subpage != Root && (PtInRect(&backRect, pt) || PtInRect(&parentCrumbRect, pt))) {
                goBack();
                return true;
            }
            if (scrollLimit) {
            auto track = scrollTrack();
            if (PtInRect(&track, pt)) {
                auto thumb = scrollThumb();
                int height = thumb.bottom - thumb.top;
                thumbGrab = PtInRect(&thumb, pt) ? pt.y - thumb.top : height / 2;
                scrollTo(scrollOffset, true);
                thumbDrag = true;
                SetCapture(window);
                SendMessageW(window, WM_MOUSEMOVE, w, l);
                startMotion();
                return true;
            }
            }
        }
        break;
    case WM_TIMER:
        if (w == 77) {
            animate();
            return true;
        }
        if (w == updatePollTimer) {
            pollUpdate();
            return true;
        }
        break;
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<RECT*>(l);
        SetWindowPos(window, nullptr, r->left, r->top, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        layout();
        if (!sheet)
            switchPage(page, subpage);
        else
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return true;
    }
    case WM_THEMECHANGED:
        if (textTheme)
            CloseThemeData(textTheme);
        textTheme = OpenThemeData(window, L"Window");
        applyStyle(style);
        break;
    case WM_SETTINGCHANGE:
    case WM_DWMCOMPOSITIONCHANGED:
        applyStyle(style);
        break;
    case WM_COMMAND:
        if (!sheet && LOWORD(w) >= 150 && LOWORD(w) <= 153 && HIWORD(w) == BN_CLICKED) {
            if (LOWORD(w) == 150) {
                if (recording)
                    setShortcut(binding);
                else {
                    recording = true;
                    SetFocus(GetDlgItem(window, 150));
                    SetDlgItemTextW(window, 150, i18n::tr(L"请按下组合键…"));
                    bindingHint(i18n::tr(L"按 Esc 取消录入，按退格键或 Delete 清除。"));
                }
            } else if (LOWORD(w) == 153)
                setShortcut(0);
            else
                acceptBinding(LOWORD(w) == 151 ? hotkey::copilot : hotkey::space);
            return true;
        }
        if (!sheet &&
            ((LOWORD(w) == 15 && HIWORD(w) == CBN_SELCHANGE) || (LOWORD(w) == 16 && HIWORD(w) == BN_CLICKED))) {
            int theme = int(SendDlgItemMessageW(window, 15, CB_GETCURSEL, 0, 0));
            applyStyle((theme == 0 ? 4 : theme - 1) | (IsDlgButtonChecked(window, 16) ? 2 : 0));
            return true;
        }
        if (!sheet && ((LOWORD(w) >= 80 && LOWORD(w) <= 97) || (LOWORD(w) >= 220 && LOWORD(w) <= 223)) &&
            HIWORD(w) == BN_CLICKED) {
            change(LOWORD(w));
            return true;
        }
        break;
    case WM_DRAWITEM: {
        auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if (d.CtlType != ODT_COMBOBOX || d.itemID == UINT(-1))
            break;
        bool on = d.itemState & ODS_SELECTED;
        SetDCBrushColor(d.hDC, on ? colors.highlight : colors.control);
        FillRect(d.hDC, &d.rcItem, HBRUSH(GetStockObject(DC_BRUSH)));
        auto r = d.rcItem;
        r.left += px(10);
        wchar_t text[256]{};
        SendMessageW(d.hwndItem, CB_GETLBTEXT, d.itemID, LPARAM(text));
        SetBkMode(d.hDC, TRANSPARENT);
        SetTextColor(d.hDC, colors.text);
        DrawTextW(d.hDC, text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        return true;
    }
    case UpdateCheck::finished:
        if (update && w == WPARAM(update.get()) && !update->running)
            checkResult();
        return true;
    case UpdateInstall::progressMsg:
        pollUpdate();
        return true;
    }
    return false;
}
} // namespace settings
