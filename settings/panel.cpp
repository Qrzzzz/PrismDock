#include "panel.h"
#include "core/hotkey.h"
#include "prism_version.h"
#include <uxtheme.h>

namespace settings {
static constexpr int width = 800, height = 552;

void Panel::create(HWND h, int choice) {
    window = h;
    BufferedPaintInit();
    textTheme = OpenThemeData(h, L"Window");
    items = {{All, 80, Nav, 14, 100, 168, 42, L"常规"},
             {All, 81, Nav, 14, 148, 168, 42, L"布局与尺寸"},
             {All, 82, Nav, 14, 196, 168, 42, L"外观与材质"},
             {All, 83, Nav, 14, 244, 168, 42, L"应用与文件"},
             {All, 86, Nav, 14, 292, 168, 42, L"交互与操作"},
             {All, 87, Nav, 14, 340, 168, 42, L"快捷键"},
             {All, 85, Nav, 14, 388, 168, 42, L"实验室"},
             {Keys, 150, Action, 228, 100, 438, 54, L"点击录入快捷键"},
             {Keys, 153, Action, 680, 109, 86, 36, L"清除"},
             {Keys, 154, Label, 228, 158, 538, 26, L""},
             {Keys, 151, Action, 314, 197, 135, 34, L"Copilot 键"},
             {Keys, 152, Action, 460, 197, 183, 34, L"Ctrl + Alt + 空格"},
             {Keys, 155, Toggle, 228, 264, 538, 38, L"数字键快速启动"},
             {Interaction, 160, Label, 228, 77, 307, 36, L"悬停预览延迟"},
             {Interaction, 161, Selector, 541, 78, 225, 34, L"悬停预览延迟"},
             {Interaction, 162, Label, 228, 137, 307, 36, L"触边停留时间"},
             {Interaction, 163, Selector, 541, 138, 225, 34, L"触边停留时间"},
             {Interaction, 164, Toggle, 228, 206, 538, 38, L"滚轮切换窗口"},
             {Interaction, 165, Toggle, 228, 265, 538, 38, L"拖着文件悬停唤出应用"},
             {Interaction, 166, Toggle, 228, 324, 538, 38, L"锁定固定项位置"},
             {Interaction, 56, Toggle, 228, 383, 538, 38, L"Shift + 单击新开窗口"},
             {Lab, 167, Toggle, 228, 218, 538, 38, L"未读消息角标（Beta）"},
             {Lab, 168, Toggle, 228, 285, 538, 38, L"任务进度（Beta）"},
             {Lab, 59, Toggle, 228, 78, 538, 36, L"窗口收放动画（Genie Beta）"},
             {All, 84, Nav, 14, 488, 168, 42, L"关于与更新"},
             {General, 110, Label, 228, 78, 190, 34, L"显示模式"},
             {General, 10, Selector, 540, 78, 226, 34, L"显示模式"},
             {General, 11, Toggle, 228, 125, 538, 36, L"触边唤出程序坞"},
             {General, 130, Label, 228, 173, 250, 36, L"唤出安全区"},
             {General, 17, Slider, 540, 164, 226, 52, L"唤出安全区宽度"},
             {General, 111, Label, 228, 225, 190, 34, L"显示器"},
             {General, 12, Selector, 540, 225, 226, 34, L"显示器"},
             {General, 30, Toggle, 228, 286, 538, 36, L"交互动画"},
             {General, 31, Toggle, 228, 327, 538, 36, L"节能模式"},
             {General, 34, Toggle, 228, 370, 538, 36, L"悬停显示项目名称"},
             {General, 32, Toggle, 228, 427, 538, 36, L"开机自启动"},

             {Layout, 112, Label, 228, 81, 190, 34, L"停靠位置"},
             {Layout, 13, Selector, 540, 81, 226, 34, L"停靠位置"},
             {Layout, 57, Toggle, 228, 420, 538, 36, L"放不下的固定项收进「更多」"},
             {Layout, 35, Toggle, 228, 137, 538, 36, L"自动适配图标大小"},

             {Appearance, 113, Label, 228, 75, 180, 34, L"设置窗口主题"},
             {Appearance, 15, Selector, 540, 75, 226, 34, L"设置窗口主题"},
             {Appearance, 16, Toggle, 228, 130, 538, 36, L"亚克力背景"},
             {Appearance, 114, Label, 228, 199, 186, 34, L"程序坞主题"},
             {Appearance, 14, Selector, 540, 199, 226, 34, L"程序坞主题"},

             {Apps, 115, Label, 228, 76, 154, 36, L"固定项"},
             {Apps, 45, Action, 402, 76, 112, 36, L"固定网页…"},
             {Apps, 38, Action, 524, 76, 112, 36, L"重置固定项"},
             {Apps, 37, Action, 646, 76, 120, 36, L"管理固定项…"},
             {Apps, 116, Label, 228, 242, 230, 36, L"最近使用黑名单"},
             {Apps, 54, Action, 646, 242, 120, 36, L"管理黑名单…"},
             {Apps, 18, Toggle, 228, 293, 538, 36, L"精简图标右键菜单"},
             {Apps, 58, Toggle, 228, 351, 538, 36, L"拖入回收站前显示提示"},
             {Apps, 36, Toggle, 228, 413, 538, 36, L"隐藏桌面上的回收站"},

             {About, 117, Label, 228, 195, 390, 38, L"当前版本"},
             {About, 94, Action, 630, 195, 136, 38, L"检查更新"},
             {About, 118, Label, 228, 246, 538, 38, L""},
             {About, 95, Action, 228, 317, 150, 36, L"查看发布说明"},
             {About, 96, Action, 390, 317, 128, 36, L"反馈问题"},
             {About, 97, Action, 530, 317, 120, 36, L"项目主页"},

             {All, 39, Action, 228, 492, 134, 38, L"重置显示参数"},
             {All, IDCANCEL, Action, 562, 492, 96, 38, L"取消"},
             {All, IDOK, Action, 670, 492, 96, 38, L"保存"}};
    static const wchar_t* names[] = {L"图标大小",     L"图标间距",        L"圆角半径", L"屏幕边距",
                                     L"不透明度",     L"折射厚度",        L"磨砂半径", L"着色强度",
                                     L"最近使用上限", L"文件与文件夹上限"};
    for (int i = 0; i < 10; i++) {
        int y = i < 4 ? 200 + 54 * i : i < 8 ? 252 + 54 * (i - 4) : 139 + 48 * (i - 8);
        int pageId = i < 4 ? Layout : i < 8 ? Appearance : Apps;
        items.push_back({pageId, 120 + i, Label, 228, y, 122, 36, names[i]});
        items.push_back({pageId, 20 + i, Slider, 355, y, 340, 36, names[i]});
        items.push_back({pageId, 60 + i, Number, 700, y + 8, 66, 21, L""});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        auto order = [](const Item& i) { return i.kind == Nav ? -1 : i.page; };
        return order(a) == order(b) ? a.y < b.y : order(a) < order(b);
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
        case Label:
            cls = L"STATIC";
            flags = WS_CHILD | SS_NOPREFIX;
            break;
        default:
            flags |= it.id == IDOK ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON;
            break;
        }
        it.handle = CreateWindowExW(0, cls, it.text, flags, 0, 0, 1, 1, h, HMENU(INT_PTR(it.id)),
                                    GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(it.handle, controlProc, it.id, DWORD_PTR(this));
    }
    SendMessageW(h, DM_SETDEFID, IDOK, 0);
    layout();
    applyStyle(choice);
    switchPage(General);
    SetDlgItemTextW(h, 117, (wstring(L"当前版本  ") + version).c_str());
    SetDlgItemTextW(h, 118, L"手动检查 GitHub 正式版，不会自动下载或安装。");
}
void Panel::decorate(HWND h, int choice) {
    auxiliary = true;
    window = h;
    dpi = GetDpiForWindow(h);
    scale = dpi / 96.;
    BufferedPaintInit();
    textTheme = OpenThemeData(h, L"Window");
    body = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Microsoft YaHei UI");
    for (HWND child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        auto type = cls(child);
        int id = GetDlgCtrlID(child);
        if (type == L"Edit" || type == L"ListBox") {
            SetWindowLongPtrW(child, GWL_EXSTYLE, GetWindowLongPtrW(child, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
            SetWindowLongPtrW(child, GWL_STYLE, GetWindowLongPtrW(child, GWL_STYLE) & ~WS_BORDER);
            SetWindowPos(child, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            if (type == L"Edit")
                SendMessageW(child, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(px(6), px(6)));
        }
        if (type != L"Button" && type != L"Static")
            continue;
        Kind kind = type == L"Static" ? Label : id == 52 ? Toggle : Action;
        items.push_back({All, id, kind, 0, 0, 0, 0, nullptr, child});
        SetWindowSubclass(child, controlProc, id, DWORD_PTR(this));
    }
    applyStyle(choice);
}
void Panel::freeFonts() {
    for (HFONT f : {body, small, strong, heading, symbols})
        if (f)
            DeleteObject(f);
    if (logo)
        DestroyIcon(logo);
}
Panel::~Panel() {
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
    scale = std::min(
        {dpi / 96., double(r.right - r.left - dx - 16) / width, double(r.bottom - r.top - dy - 16) / height});
    int w = px(width) + dx, h = px(height) + dy;
    RECT prev{};
    GetWindowRect(window, &prev);
    int x = body ? prev.left : (r.left + r.right - w) / 2, y = body ? prev.top : (r.top + r.bottom - h) / 2;
    SetWindowPos(window, nullptr, std::clamp(x, int(r.left), int(r.right) - w),
                 std::clamp(y, int(r.top), int(r.bottom) - h), w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    freeFonts();
    auto font = [&](int size, int weight, const wchar_t* face = L"Microsoft YaHei UI") {
        return CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                           DEFAULT_PITCH, face);
    };
    body = font(14, FW_NORMAL);
    small = font(12, FW_NORMAL);
    strong = font(15, FW_SEMIBOLD);
    heading = font(24, FW_SEMIBOLD);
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
        SetWindowPos(it.handle, nullptr, a.left, a.top, a.right - a.left,
                     it.kind == Selector ? px(250) : a.bottom - a.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
bool Panel::motionEnabled() const {
    return !reduceMotion && (auxiliary || IsDlgButtonChecked(window, 30));
}
void Panel::shiftPage(int offset) {
    pageShift = offset;
    auto batch = BeginDeferWindowPos(16);
    for (auto& it : items)
        if (it.page == page)
            batch = DeferWindowPos(batch, it.handle, nullptr, px(it.x), px(it.y) + offset, 0, 0,
                                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (batch)
        EndDeferWindowPos(batch);
}
void Panel::switchPage(Page next) {
    navStart = navY;
    for (const auto& item : items)
        if (item.id == 80 + next)
            navGoal = item.y;
    direction = next == page || !motionEnabled() ? 0 : navGoal > navStart ? 1 : -1;
    if (!direction)
        navY = navGoal;
    transitionStart = seconds();
    page = next;
    if (direction)
        startMotion();
    shiftPage(direction * px(11));
    for (auto& item : items) {
        bool show = (item.page == All || item.page == page);
        if (item.id == 39 &&
            (page == Apps || page == About || page == Lab || page == Keys || page == Interaction))
            show = false;
        if (item.kind == Nav && !direction)
            item.mark = item.id == 80 + page;
        ShowWindow(item.handle, show ? SW_SHOWNA : SW_HIDE);
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void Panel::applyStyle(int next) {
    style = next;
    int effective = initialAppearance(next);
    transparent = surface::setBackdrop(window, effective);
    colors = surface::palette(effective, transparent);
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    reduceMotion = !animations;
    if (auxiliary) {
        for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            auto type = cls(child);
            if (type == L"Edit" || type == L"ListBox")
                SetWindowTheme(child, colors.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        }
    }
    for (auto& item : items)
        if (item.kind == Selector) {
            COMBOBOXINFO b{sizeof b};
            if (GetComboBoxInfo(item.handle, &b))
                SetWindowTheme(b.hwndList, colors.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
}
void Panel::setPins(size_t count) {
    SetDlgItemTextW(window, 115, (L"固定项   " + std::to_wstring(count)).c_str());
}
void Panel::note(const wstring& text) {
    status = text;
    auto r = area(10, 431, 180, 54);
    InvalidateRect(window, &r, FALSE);
}
void Panel::change(int id) {
    if (id >= 80 && id <= 87)
        switchPage(Page(id - 80));
    else if (id == 94) {
        if (update && update->running)
            return;
        if (update && update->latest && *update->latest > parseVersion(version).value()) {
            auto prompt = L"下载并安装 PrismDock v" + formatVersion(*update->latest) +
                          L"？下载并校验后会重启程序。若有未保存的设置，本次更新会取消。";
            if (MessageBoxW(window, prompt.c_str(), L"确认更新",
                            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
                if (installUpdate(GetWindow(window, GW_OWNER), *update->latest))
                    SetDlgItemTextW(window, 118, L"正在下载并校验，完成后将重启。请先保存正在编辑的设置。");
                else
                    SetDlgItemTextW(window, 118, L"无法启动更新程序，请重试或打开发布说明。");
            }
            return;
        }
        SetDlgItemTextW(window, 118, L"正在连接 GitHub…");
        SetDlgItemTextW(window, 94, L"正在检查…");
        EnableWindow(GetDlgItem(window, 94), FALSE);
        update = UpdateCheck::start(window);
    } else if (id >= 95 && id <= 97) {
        const wchar_t* url = id == 95   ? latestUrl
                             : id == 96 ? L"https://github.com/Qrzzzz/PrismDock/issues"
                                        : L"https://github.com/Qrzzzz/PrismDock";
        if (INT_PTR(ShellExecuteW(window, L"open", url, nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            SetDlgItemTextW(window, 118, L"无法打开浏览器，请检查默认浏览器设置。");
    }
}
void Panel::checkResult() {
    EnableWindow(GetDlgItem(window, 94), TRUE);
    SetDlgItemTextW(window, 94, L"再次检查");
    wstring message;
    if (!update->latest)
        message = L"检查失败，请检查网络后重试，或直接查看发布说明。";
    else {
        auto local = parseVersion(version).value();
        auto tag = L"v" + formatVersion(*update->latest);
        if (*update->latest > local) {
            message = L"发现新版本 " + tag + L"，确认后将自动安装并重启。";
            SetDlgItemTextW(window, 94, L"安装更新…");
        } else if (*update->latest == local)
            message = L"已是最新正式版 " + tag;
        else
            message = L"当前构建领先于最新正式版 " + tag;
    }
    SetDlgItemTextW(window, 118, message.c_str());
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
    bindingHint(binding == hotkey::copilot ? L"启用后接管 Win + Shift + F23，清除后恢复系统操作。"
                : binding                  ? L"点击上方按键重新录入，保存后生效。"
                                           : L"当前未启用。按下自定义组合键，或选择下方预设。");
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
        bindingHint(L"请配合 Ctrl、Alt 或 Win 使用，也可以单独按功能键。");
        return;
    }
    if (value != hotkey::copilot) {
        if (key == VK_F12 || key == VK_SNAPSHOT || (key == 'S' && mods == (MOD_WIN | MOD_SHIFT)) ||
            (key == VK_TAB && (mods & MOD_ALT)) || (key == 'L' && (mods & MOD_WIN)) ||
            !RegisterHotKey(window, 150, mods, key)) {
            bindingHint(L"组合键已占用或由系统保留，请换一组。");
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
    case WM_TIMER:
        if (w == 77) {
            animate();
            return true;
        }
        break;
    case WM_DPICHANGED: {
        if (auxiliary)
            break;
        auto r = reinterpret_cast<RECT*>(l);
        SetWindowPos(window, nullptr, r->left, r->top, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        layout();
        switchPage(page);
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
        if (LOWORD(w) >= 150 && LOWORD(w) <= 153 && HIWORD(w) == BN_CLICKED) {
            if (LOWORD(w) == 150) {
                if (recording)
                    setShortcut(binding);
                else {
                    recording = true;
                    SetFocus(GetDlgItem(window, 150));
                    SetDlgItemTextW(window, 150, L"请按下组合键…");
                    bindingHint(L"按 Esc 取消录入，按退格键或 Delete 清除。");
                }
            } else if (LOWORD(w) == 153)
                setShortcut(0);
            else
                acceptBinding(LOWORD(w) == 151 ? hotkey::copilot : hotkey::space);
            return true;
        }
        if ((LOWORD(w) == 15 && HIWORD(w) == CBN_SELCHANGE) || (LOWORD(w) == 16 && HIWORD(w) == BN_CLICKED)) {
            int theme = int(SendDlgItemMessageW(window, 15, CB_GETCURSEL, 0, 0));
            applyStyle((theme == 0 ? 4 : theme - 1) | (IsDlgButtonChecked(window, 16) ? 2 : 0));
            return true;
        }
        if (LOWORD(w) >= 80 && LOWORD(w) <= 97 && HIWORD(w) == BN_CLICKED) {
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
    }
    return false;
}
} // namespace settings
