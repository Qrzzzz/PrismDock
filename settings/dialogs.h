#pragma once
#include "catalog.h"
#include "core/hotkey.h"
#include "core/library_categories.h"
#include "dock/layout.h"
#include "panel.h"
#include <commdlg.h>
#include <knownfolders.h>
namespace settings {
inline COMDLG_FILTERSPEC iconFilter() {
    return {i18n::tr(L"图标、图片和程序"), L"*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.exe;*.dll"};
}
inline COMDLG_FILTERSPEC configFilter() { return {i18n::tr(L"PrismDock 配置文件"), L"*.ini"}; }
inline vector<library_categories::CatalogItem> collectLibraryCatalog() {
    std::unordered_map<wstring, wstring> folderByStem;
    auto scanRoot = [&](REFKNOWNFOLDERID fid) {
        PWSTR root = nullptr;
        if (FAILED(SHGetKnownFolderPath(fid, 0, nullptr, &root)) || !root)
            return;
        fs::path base(root);
        CoTaskMemFree(root);
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(base, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec))
                continue;
            auto ext = library_categories::toLowerTrim(it->path().extension().wstring());
            if (ext != L".lnk")
                continue;
            auto rel = fs::relative(it->path().parent_path(), base, ec);
            wstring folderName = (!ec && !rel.empty() && rel != L".") ? rel.begin()->wstring() : L"";
            if (!folderName.empty())
                folderByStem.try_emplace(library_categories::toLowerTrim(it->path().stem().wstring()), folderName);
        }
    };
    scanRoot(FOLDERID_CommonPrograms);
    scanRoot(FOLDERID_Programs);

    integration::IconBatch batch;
    auto appPins = batch.applications(false);
    auto targetPins = batch.applications(true);
    std::unordered_map<wstring, wstring> targetByPath;
    targetByPath.reserve(targetPins.size());
    for (auto& tp : targetPins)
        targetByPath.emplace(std::move(tp.path), std::move(tp.name));

    auto steamPins = integration::steamApps();
    std::unordered_set<wstring> seen;
    vector<library_categories::CatalogItem> items;

    auto addItem = [&](const Pin& pin, const wstring& targetPath) {
        wstring name = library_categories::trimCopy(pin.name);
        if (name.empty() || library_categories::isNoiseApp(name, pin.path, targetPath))
            return;
        wstring key = library_categories::toLowerTrim(name);
        if (!seen.insert(key).second)
            return;
        wstring exe;
        if (!targetPath.empty())
            exe = fs::path(targetPath).filename().wstring();
        else if (library_categories::toLowerTrim(pin.path).starts_with(L"steam://"))
            exe = L"steam";
        wstring folderName;
        if (auto it = folderByStem.find(key); it != folderByStem.end())
            folderName = it->second;
        items.push_back({std::move(name), std::move(exe), std::move(folderName)});
    };

    for (const auto& sp : steamPins)
        addItem(sp, sp.directory);
    for (const auto& ap : appPins) {
        wstring target;
        if (auto it = targetByPath.find(ap.path); it != targetByPath.end())
            target = it->second;
        addItem(ap, target);
    }
    std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
        return lstrcmpiW(a.displayName.c_str(), b.displayName.c_str()) < 0;
    });
    return items;
}
inline wstring fileDialogResult(HWND h, IFileDialog& dialog) {
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dialog.Show(h)) || FAILED(dialog.GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        return {};
    wstring result(path);
    CoTaskMemFree(path);
    return result;
}
inline wstring choose(HWND h, bool dir = false, const COMDLG_FILTERSPEC* filter = nullptr) {
    ComPtr<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))))
        return {};
    DWORD flags;
    d->GetOptions(&flags);
    d->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_NODEREFERENCELINKS | (dir ? FOS_PICKFOLDERS : 0));
    if (filter)
        d->SetFileTypes(1, filter);
    return fileDialogResult(h, *d.Get());
}
inline wstring chooseBackup(HWND h) {
    ComPtr<IFileSaveDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))))
        return {};
    d->SetOptions(FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_OVERWRITEPROMPT);
    auto cf = configFilter();
    d->SetFileTypes(1, &cf);
    d->SetDefaultExtension(L"ini");
    d->SetFileName(L"PrismDock.ini");
    return fileDialogResult(h, *d.Get());
}
inline wstring trimField(wstring text) {
    auto first = text.find_first_not_of(L" \t\r\n");
    if (first == wstring::npos)
        return {};
    auto last = text.find_last_not_of(L" \t\r\n");
    return text.substr(first, last - first + 1);
}
inline wstring normalizeWebUrl(wstring url) {
    url = trimField(std::move(url));
    if (url.find(L"://") == wstring::npos && url.find(L'.') != wstring::npos &&
        url.find_first_of(L" \t\r\n\\") == wstring::npos)
        url = L"https://" + url;
    return url;
}
inline wstring editText(HWND h, int id) {
    int capacity = GetWindowTextLengthW(GetDlgItem(h, id)) + 1;
    wstring text(capacity, L'\0');
    text.resize(GetDlgItemTextW(h, id, text.data(), capacity));
    return text;
}
inline wstring editPath(HWND h, int id) {
    auto text = trimField(editText(h, id));
    if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"')
        text = text.substr(1, text.size() - 2);
    return text;
}
struct Dialog {
    struct BlacklistRow {
        wstring path, name;
        integration::Icon icon;
    };
    Config& cfg;
    vector<wstring> monitors{L"", L"*"};
    vector<int> savedControls;
    int fileLimit = 8;
    Pin pin;
    integration::Icon previewAsset;
    Catalog catalog;
    vector<Pin> selectedPins, draft;
    vector<wstring> excluded;
    vector<BlacklistRow> blacklistRows;
    Panel panel;
    int id{}, parentStyle = -1;
    bool layoutChanged = false, deferredSave = false, initializing = false;
    HWND window{};
    static constexpr UINT closed = WM_APP + 64, previewChanged = WM_APP + 66, imported = WM_APP + 68;
    vector<HWND> guides;
    static constexpr UINT guideTimer = 78;
    static constexpr UINT previewTimer = 80;
    static constexpr UINT editorPreviewTimer = 81;
    bool previewQueued = false;
    static constexpr int previews[] = {0, 150, 250, 360, 500, 750, 1000};
    static constexpr int edges[] = {0, 100, 250, 500};
    static constexpr int folderLimits[] = {5, 7, 10, 12};
    static constexpr int DockVisual::* fields[] = {&DockVisual::size,    &DockVisual::gap,
                                                   &DockVisual::margin,  &DockVisual::opacity,
                                                   &DockVisual::bend,    &DockVisual::blur,
                                                   &DockVisual::tint};
    DockVisual visual(HWND h) const {
        DockVisual result;
        result.side = int(SendDlgItemMessageW(h, 13, CB_GETCURSEL, 0, 0));
        result.theme = int(SendDlgItemMessageW(h, 14, CB_GETCURSEL, 0, 0));
        result.adaptive = IsDlgButtonChecked(h, 35) != 0;
        result.reflections = IsDlgButtonChecked(h, 169) != 0;
        result.squircleIcons = IsDlgButtonChecked(h, 170) != 0;
        for (int i = 0; i < 7; ++i)
            result.*fields[i] = int(SendDlgItemMessageW(h, 20 + i, TBM_GETPOS, 0, 0));
        return result;
    }
    void queuePreview(HWND h) {
        if (!previewQueued)
            previewQueued = SetTimer(h, previewTimer, 35, nullptr) != 0;
    }
    void hideGuides(HWND h) {
        KillTimer(h, guideTimer);
        for (auto guide : guides)
            DestroyWindow(guide);
        guides.clear();
    }
    void previewEdge(HWND h, const wstring& monitor, int side, int width) {
        Config selection;
        selection.monitor = monitor;
        auto targets = Layout::displays(selection);
        if (guides.size() != targets.size())
            hideGuides(h);
        for (size_t i = 0; i < targets.size(); ++i) {
            MONITORINFO info{sizeof info};
            if (!GetMonitorInfoW(targets[i], &info))
                break;
            UINT x = 96, y = 96;
            GetDpiForMonitor(targets[i], MDT_EFFECTIVE_DPI, &x, &y);
            auto r = Layout::edgeZone(info, x / 96.f, side, width);
            if (i == guides.size()) {
                auto guide = CreateWindowExW(
                    WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                    L"STATIC", nullptr, WS_POPUP, 0, 0, 0, 0, h, nullptr, GetModuleHandleW(nullptr), nullptr);
                if (!guide)
                    break;
                guides.push_back(guide);
            }
            POINT dest{r.left, r.top}, origin{};
            SIZE size{r.right - r.left, r.bottom - r.top};
            BITMAPINFO bi{{sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB}};
            auto dc = CreateCompatibleDC(nullptr);
            void* bits{};
            auto bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap) {
                auto old = SelectObject(dc, bitmap);
                RECT box{0, 0, size.cx, size.cy};
                auto& colors = panel.theme();
                Paint p{dc, nullptr, colors, box, static_cast<RGBQUAD*>(bits), int(size.cx)};
                int stroke = MulDiv(1, x, 96), radius = MulDiv(8, x, 96);
                p.fill(box, colors.accent, radius, 220);
                InflateRect(&box, -stroke, -stroke);
                p.fill(box, colors.accent, radius - stroke, 64);
                int cx = size.cx / 2, cy = size.cy / 2, length = MulDiv(22, x, 96);
                int dx = side < 2 ? length : stroke, dy = side < 2 ? stroke : length;
                p.fill({cx - dx, cy - dy, cx + dx, cy + dy},
                       surface::mix(colors.accent, RGB(255, 255, 255), .55f), stroke, 245);
                BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                UpdateLayeredWindow(guides[i], nullptr, &dest, &size, dc, &origin, 0, &blend, ULW_ALPHA);
                ShowWindow(guides[i], SW_SHOWNOACTIVATE);
                SelectObject(dc, old);
                DeleteObject(bitmap);
            }
            DeleteDC(dc);
        }
        SetTimer(h, guideTimer, 1200, nullptr);
    }
    vector<int> controls(HWND h) const {
        vector<int> values{panel.appearance(), fileLimit, int(SendDlgItemMessageW(h, 17, TBM_GETPOS, 0, 0))};
        values.push_back(panel.shortcut());
        for (int k : {10, 12, 13, 14, 19, 161, 163, 205, 211, 213, 215, 217, 230, 232})
            values.push_back(int(SendDlgItemMessageW(h, k, CB_GETCURSEL, 0, 0)));
        for (int k : {11, 18, 30, 31, 32, 34, 35, 36, 57, 58, 59, 155, 164, 165, 166, 168, 169, 170,
                      200, 201, 202, 203, 218, 219})
            values.push_back(IsDlgButtonChecked(h, k));
        for (int k = 20; k <= 27; ++k)
            values.push_back(int(SendDlgItemMessageW(h, k, TBM_GETPOS, 0, 0)));
        return values;
    }
    bool modified(HWND h) const {
        if (savedControls.empty())
            return false;
        auto focus = GetFocus();
        int field = GetDlgCtrlID(focus);
        return (field >= 60 && field <= 68 && GetParent(focus) == h &&
                SendMessageW(focus, EM_GETMODIFY, 0, 0)) ||
               controls(h) != savedControls || draft != cfg.pins || excluded != cfg.excluded;
    }
    void finish(HWND h, int result) {
        if (window) {
            auto owner = GetWindow(h, GW_OWNER);
            DestroyWindow(h);
            window = nullptr;
            PostMessageW(owner, closed, result, 0);
        } else
            EndDialog(h, result);
    }
    void cancel(HWND h) {
        if (id != 101 || !modified(h) ||
            confirm(h, panel.appearance(), i18n::tr(L"放弃未保存的更改？"),
                    i18n::tr(L"关闭设置将放弃本次更改，程序坞会恢复到上次保存的状态。"), i18n::tr(L"放弃并关闭"),
                    i18n::tr(L"继续编辑"), true, true)) {
            if (id == 101)
                i18n::set(cfg.language);
            finish(h, IDCANCEL);
        }
    }
    bool show(HWND owner) {
        id = 101;
        window =
            CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner, proc, LPARAM(this));
        if (!window)
            return false;
        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_SHOWWINDOW);
        SetForegroundWindow(window);
        return true;
    }
    static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_INITDIALOG)
            SetWindowLongPtrW(h, DWLP_USER, l);
        auto self = (Dialog*)GetWindowLongPtrW(h, DWLP_USER);
        return self ? self->handle(h, m, w, l) : FALSE;
    }
    bool open(HWND owner, int id) {
        this->id = id;
        return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner, proc, LPARAM(this)) ==
               IDOK;
    }
    static BlacklistRow makeBlacklistRow(const wstring& path) {
        Pin p{path};
        auto icon = integration::load(p);
        auto name = integration::title(p);
        if (name.empty())
            name = fs::path(path).stem().wstring();
        if (name.empty())
            name = path;
        return {path, std::move(name), std::move(icon)};
    }
    void refreshSummaries(HWND h) {
        if (id != 101)
            return;
        auto comboText = [&](int k) -> wstring {
            int cur = int(SendDlgItemMessageW(h, k, CB_GETCURSEL, 0, 0));
            if (cur < 0)
                return {};
            wchar_t buf[128]{};
            SendDlgItemMessageW(h, k, CB_GETLBTEXT, cur, LPARAM(buf));
            return buf;
        };
        // 220: Edge summon & safe zone
        int mode = int(SendDlgItemMessageW(h, 10, CB_GETCURSEL, 0, 0));
        bool edgeOn = IsDlgButtonChecked(h, 11) != 0;
        if (mode == 0) {
            panel.setEntrySummary(220, i18n::tr(L"当前为常驻显示，切换隐藏模式后生效"));
        } else if (!edgeOn) {
            panel.setEntrySummary(220, i18n::tr(L"已关闭"));
        } else {
            int ew = int(SendDlgItemMessageW(h, 17, TBM_GETPOS, 0, 0));
            wstring zone = i18n::tr(ew <= 40 ? L"窄" : ew <= 80 ? L"标准" : L"宽");
            panel.setEntrySummary(220, i18n::fmt(L"已开启 · {0} · {1}", {comboText(163), zone}));
        }
        // 221: Pinned folders
        {
            static constexpr int folderLimits[] = {5, 7, 10, 12};
            wstring clickText = comboText(211);
            if (IsDlgButtonChecked(h, 218) && int(SendDlgItemMessageW(h, 211, CB_GETCURSEL, 0, 0)) == 0) {
                int cols = std::clamp(int(SendDlgItemMessageW(h, 230, CB_GETCURSEL, 0, 0)) + 2, 2, 5);
                int perCol = folderLimits[std::clamp(int(SendDlgItemMessageW(h, 217, CB_GETCURSEL, 0, 0)), 0, 3)];
                clickText = i18n::fmt(L"扇形多列（{0}×{1}）", {std::to_wstring(cols), std::to_wstring(perCol)});
            }
            panel.setEntrySummary(
                221, i18n::fmt(L"{0} · {1} · {2}", {clickText, comboText(213), comboText(217)}));
        }
        // 222: Hover & window previews
        {
            bool namesOn = IsDlgButtonChecked(h, 34) != 0;
            bool prevOn = IsDlgButtonChecked(h, 200) != 0;
            bool peekOn = IsDlgButtonChecked(h, 201) != 0;
            vector<wstring> parts;
            if (namesOn)
                parts.push_back(i18n::tr(L"显示名称"));
            if (prevOn)
                parts.push_back(i18n::fmt(L"缩略图预览（{0}）", {comboText(161)}));
            if (prevOn && peekOn)
                parts.push_back(L"Peek");
            if (parts.empty())
                panel.setEntrySummary(222, i18n::tr(L"已关闭"));
            else {
                wstring joined = parts[0];
                for (size_t i = 1; i < parts.size(); ++i)
                    joined += L" · " + parts[i];
                panel.setEntrySummary(222, joined);
            }
        }
        // 223: Shortcuts & quick launch
        {
            int chord = panel.shortcut();
            if (!chord)
                panel.setEntrySummary(223, i18n::tr(L"未设置全局快捷键"));
            else if (IsDlgButtonChecked(h, 155))
                panel.setEntrySummary(223, i18n::fmt(L"{0} · 数字键快速启动已开", {hotkey::name(chord)}));
            else
                panel.setEntrySummary(223, hotkey::name(chord));
        }
    }
    INT_PTR handle(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (id == 101) {
            if (m == WM_INITDIALOG)
                panel.create(h, cfg.appearance);
            if (m == WM_CLOSE) {
                cancel(h);
                return TRUE;
            }
            if (m == WM_TIMER && w == previewTimer) {
                KillTimer(h, previewTimer);
                previewQueued = false;
                SendMessageW(GetWindow(h, GW_OWNER), previewChanged, 0, LPARAM(h));
                return TRUE;
            }
        } else if (m == WM_INITDIALOG) {
            int style = parentStyle < 0 ? cfg.appearance : parentStyle;
            panel.createSheet(h, style, id, !pin.path.empty(), deferredSave);
        }
        bool switching =
            id == 101 && m == WM_COMMAND && HIWORD(w) == BN_CLICKED && panel.changingPage(LOWORD(w));
        if (!guides.empty()) {
            if (m == WM_TIMER && w == guideTimer) {
                POINT pt{};
                GetCursorPos(&pt);
                auto slider = GetDlgItem(h, 17);
                if (GetCapture() != slider && WindowFromPoint(pt) != slider)
                    hideGuides(h);
                return TRUE;
            }
            if (switching || m == WM_DESTROY || (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
                (m == WM_COMMAND && LOWORD(w) != 17))
                hideGuides(h);
        }
        if (panel.handle(m, w, l)) {
            if (id == 101 && m == WM_COMMAND) {
                refreshSummaries(h);
                panel.setDirty(modified(h));
            }
            return TRUE;
        }
        auto send = [&](int k, UINT msg, WPARAM a = 0, LPARAM b = 0) {
            return SendDlgItemMessageW(h, k, msg, a, b);
        };
        auto selected = [&](int k) { return int(send(k, CB_GETCURSEL)); };
        auto readEditor = [&] {
            Pin draftPin = pin;
            draftPin.name = editText(h, 40);
            draftPin.icon = editPath(h, 41);
            if (id == 105)
                draftPin.path = normalizeWebUrl(editText(h, 44));
            else {
                draftPin.path = editPath(h, 175);
                draftPin.arguments = editText(h, 176);
                draftPin.directory = editPath(h, 177);
            }
            return draftPin;
        };
        auto refreshPreview = [&](bool reloadIcon) {
            auto draftPin = readEditor();
            if (reloadIcon || !previewAsset) {
                Pin iconPin = draftPin;
                if (id == 105 && iconPin.path.empty())
                    iconPin.path = L"https://example.com";
                previewAsset = integration::load(iconPin);
            }
            wstring title = draftPin.name;
            wstring detail;
            if (id == 105) {
                auto host = integration::webHost(draftPin.path);
                if (title.empty())
                    title = host.empty() ? wstring(i18n::tr(L"新网页快捷方式")) : host;
                detail = draftPin.path.empty() ? wstring(i18n::tr(L"输入网址后自动识别域名，留空名称将使用域名"))
                         : host.empty()        ? wstring(i18n::tr(L"请输入有效的 http:// 或 https:// 网址"))
                                               : draftPin.path;
            } else {
                if (title.empty())
                    title = integration::title(draftPin);
                detail = draftPin.path;
            }
            panel.setPreview(previewAsset ? previewAsset->image : nullptr, title, detail);
        };
        if ((id == 102 || id == 105) && m == WM_TIMER && w == editorPreviewTimer) {
            KillTimer(h, editorPreviewTimer);
            refreshPreview(true);
            return TRUE;
        }
        static constexpr int lo[] = {24, 0, 0, 25, 0, 0, 0, 0},
                             hi[] = {100, 32, 150, 100, 42, 24, 95, 8};
        static constexpr int anchors[] = {50, 9, 10, 96, 18, 4, 22, Config::defaultRecent};
        auto readout = [&](int i) {
            int v = int(send(20 + i, TBM_GETPOS));
            auto text = std::to_wstring(v);
            if (i == 3 || i == 6)
                text += L"%";
            else if (i < 3)
                text += L" px";
            if (i == 0 && IsDlgButtonChecked(h, 35))
                text = i18n::tr(L"自动");
            SetDlgItemTextW(h, 60 + i, text.c_str());
        };
        auto syncLimit = [&] {
            int total = int(send(27, TBM_GETPOS));
            EnableWindow(GetDlgItem(h, 28), total > 0);
            EnableWindow(GetDlgItem(h, 68), total > 0);
            send(28, TBM_SETRANGEMAX, FALSE, std::max(1, total));
            send(28, TBM_SETPOS, TRUE, std::min(fileLimit, total));
            SetDlgItemTextW(h, 68, total ? std::to_wstring(std::min(fileLimit, total)).c_str() : L"—");
        };
        auto syncEdge = [&] {
            bool smart = selected(10) == int(Mode::Intelligent);
            EnableWindow(GetDlgItem(h, 11), smart);
            for (int k : {17, 130, 162, 163})
                EnableWindow(GetDlgItem(h, k), smart && IsDlgButtonChecked(h, 11));
        };
        auto syncHover = [&] {
            bool enabled = IsDlgButtonChecked(h, 200) != 0;
            for (int k : {160, 161})
                EnableWindow(GetDlgItem(h, k), enabled);
        };
        auto syncFolder = [&] {
            bool expand = selected(211) == int(FolderClick::Expand);
            for (int k : {212, 213, 214, 215, 216, 217})
                EnableWindow(GetDlgItem(h, k), expand);
        };
        auto syncFolderGrid = [&] {
            bool enabled = IsDlgButtonChecked(h, 218) != 0;
            for (int k : {229, 230, 231, 232})
                EnableWindow(GetDlgItem(h, k), enabled);
        };
        auto setSlider = [&](int i, int value) {
            send(20 + i, TBM_SETPOS, TRUE, value);
            readout(i);
        };
        auto sliders = [&] {
            send(17, TBM_SETRANGE, TRUE, MAKELONG(0, 2));
            send(17, TBM_CLEARTICS, FALSE);
            send(17, TBM_SETTIC, 0, 1);
            send(17, TBM_SETPOS, TRUE, cfg.edgeWidth);
            fileLimit = cfg.recentFiles;
            CheckDlgButton(h, 35, cfg.adaptive);
            for (int i = 0; i < 8; i++) {
                send(20 + i, TBM_SETRANGE, TRUE, MAKELONG(lo[i], hi[i]));
                send(20 + i, TBM_CLEARTICS, FALSE);
                send(20 + i, TBM_SETTIC, 0, anchors[i]);
                setSlider(i, i < 7 ? cfg.*fields[i] : cfg.recent);
            }
            syncLimit();
        };
        auto populateCombos = [&](bool fromConfig) {
            auto combo = [&](int k, int i, const vector<wstring>& options) {
                int keep = fromConfig ? i : std::max(0, selected(k));
                send(k, CB_RESETCONTENT);
                for (auto& v : options)
                    send(k, CB_ADDSTRING, 0, LPARAM(v.c_str()));
                send(k, CB_SETCURSEL, std::clamp(keep, 0, int(options.size()) - 1));
            };
            combo(19, cfg.language,
                  {i18n::tr(L"跟随系统"), L"简体中文", L"繁體中文", L"English", L"日本語", L"한국어"});
            combo(10, int(cfg.mode),
                  {i18n::tr(L"仅在桌面显示"), i18n::tr(L"智能隐藏"), i18n::tr(L"始终显示")});
            auto delays = [&](int k, int value, const auto& options) {
                vector<wstring> labels;
                int index = 0;
                for (int ms : options) {
                    if (ms == value)
                        index = int(labels.size());
                    labels.push_back(ms ? i18n::fmt(L"{0} 毫秒", {std::to_wstring(ms)})
                                        : wstring(i18n::tr(L"立即")));
                }
                combo(k, index, labels);
            };
            delays(161, cfg.previewDelay, previews);
            delays(163, cfg.edgeDelay, edges);
            combo(205, int(cfg.singleWindowClick),
                  {i18n::tr(L"在前台时最小化"), i18n::tr(L"仅激活窗口"), i18n::tr(L"启动新窗口")});
            combo(211, int(cfg.folderClick), {i18n::tr(L"展开预览"), i18n::tr(L"直接打开")});
            combo(213, int(cfg.folderAction), {i18n::tr(L"底部"), i18n::tr(L"顶部"), i18n::tr(L"隐藏")});
            combo(215, int(cfg.folderSort),
                  {i18n::tr(L"修改时间"), i18n::tr(L"名称"), i18n::tr(L"文件夹优先")});
            int limitIdx = 1;
            for (int i = 0; i < 4; ++i)
                if (folderLimits[i] == cfg.folderLimit)
                    limitIdx = i;
            combo(217, limitIdx,
                  {i18n::fmt(L"{0} 项", {L"5"}), i18n::fmt(L"{0} 项", {L"7"}),
                   i18n::fmt(L"{0} 项", {L"10"}), i18n::fmt(L"{0} 项", {L"12"})});
            combo(230, std::clamp(cfg.folderGridCols, 2, 5) - 2,
                  {i18n::fmt(L"{0} 列", {L"2"}), i18n::fmt(L"{0} 列", {L"3"}),
                   i18n::fmt(L"{0} 列", {L"4"}), i18n::fmt(L"{0} 列", {L"5"})});
            combo(232, std::clamp(cfg.folderGridOrder, 0, 1),
                  {i18n::tr(L"从上到下（同资源管理器）"), i18n::tr(L"由近到远（扇形展开）")});
            combo(13, cfg.side, {i18n::tr(L"底部"), i18n::tr(L"顶部"), i18n::tr(L"左侧"), i18n::tr(L"右侧")});
            combo(14, cfg.theme, {i18n::tr(L"跟随系统"), i18n::tr(L"浅色"), i18n::tr(L"深色")});
            combo(15, cfg.appearance >= 4 ? 0 : 1 + (cfg.appearance & 1),
                  {i18n::tr(L"跟随系统"), i18n::tr(L"浅色"), i18n::tr(L"深色")});
            auto list = monitors;
            list[0] = i18n::tr(L"主显示器");
            list[1] = i18n::tr(L"全部显示器");
            int monitor = 0;
            for (int i = 1; i < int(monitors.size()); i++)
                if (monitors[i] == cfg.monitor)
                    monitor = i;
            if (!monitor && !cfg.monitor.empty()) {
                monitor = int(monitors.size());
                list.push_back(i18n::fmt(L"{0}（未连接）", {cfg.monitor.substr(0, CCHDEVICENAME)}));
            }
            combo(12, monitor, list);
        };
        auto resetPage = [&] {
            auto page = panel.currentPage();
            int sub = panel.currentSubpage();
            static constexpr const wchar_t* scopes[] = {
                L"语言、显示模式、显示器、触边唤出、交互动画、节能模式和开机自启动。",
                L"停靠位置、自动适配图标大小、图标大小、图标间距和屏幕边距。",
                L"设置窗口主题、亚克力背景、程序坞主题、不透明度、折射厚度、磨砂半径、着色强度、图标映色和 1:1 实色图标自动圆角。",
                L"固定项列表、锁定与溢出、固定文件夹设置、最近使用与文件数量上限、黑名单、右键菜单、回收站提示和桌面图标。",
                L"",
                L"窗口收放动画、任务进度、扇形多列网格和 App 资源库。",
                L"悬停名称、缩略图与延迟、Peek、中键关闭缩略图、单击行为、中键启动、滚轮切换、拖放唤出、全局快捷键和数字键快速启动。",
                L""};
            static_assert(std::size(scopes) == Panel::All);
            const wchar_t* scopeKey =
                sub == Panel::SubEdge      ? L"触边唤出开关、触边停留时间和唤出安全区宽度。"
                : sub == Panel::SubFolders ? L"固定文件夹单击行为、打开入口位置、排序方式和最多显示项数。"
                : sub == Panel::SubHover   ? L"悬停显示项目名称、窗口缩略图预览、预览延迟、Peek 和中键关闭缩略图。"
                : sub == Panel::SubShortcuts ? L"全局唤出快捷键和数字键快速启动。"
                                             : scopes[page];
            auto label = Panel::resetLabel(page, sub);
            if (!*label ||
                !confirm(h, panel.appearance(), label,
                         i18n::fmt(L"将恢复默认值：{0}\n点击「保存」后保留这些更改。", {i18n::tr(scopeKey)}),
                         i18n::tr(L"恢复默认"), i18n::tr(L"取消"), true, true))
                return;
            Config defaults;
            auto check = [&](int k, bool enabled) { CheckDlgButton(h, k, enabled); };
            auto select = [&](int k, int index) { send(k, CB_SETCURSEL, index); };
            if (sub == Panel::SubEdge) {
                check(11, defaults.edge);
                select(163, 0);
                send(17, TBM_SETPOS, TRUE, defaults.edgeWidth);
            } else if (sub == Panel::SubFolders) {
                select(211, int(defaults.folderClick));
                select(213, int(defaults.folderAction));
                select(215, int(defaults.folderSort));
                select(217, 1);
                syncFolder();
            } else if (sub == Panel::SubHover) {
                check(34, defaults.names);
                check(200, defaults.hoverPreviews);
                check(201, defaults.peek);
                check(203, defaults.middleClose);
                select(161, int(std::find(std::begin(previews), std::end(previews), defaults.previewDelay) -
                                std::begin(previews)));
                syncHover();
            } else if (sub == Panel::SubShortcuts) {
                panel.setShortcut(defaults.shortcut);
                check(155, defaults.digits);
            } else
            switch (page) {
            case Panel::General:
                select(19, defaults.language);
                i18n::set(defaults.language);
                populateCombos(false);
                select(10, int(defaults.mode));
                select(12, 0);
                check(11, defaults.edge);
                select(163, 0);
                send(17, TBM_SETPOS, TRUE, defaults.edgeWidth);
                check(30, defaults.motion);
                check(31, defaults.eco);
                check(32, false);
                readout(0);
                panel.setPins(draft.size());
                panel.retranslate();
                break;
            case Panel::Layout:
                select(13, defaults.side);
                check(35, true);
                for (int i = 0; i < 3; ++i)
                    setSlider(i, defaults.*fields[i]);
                queuePreview(h);
                break;
            case Panel::Appearance:
                select(14, defaults.theme);
                select(15, 0);
                check(16, (defaults.appearance & 2) != 0);
                panel.applyStyle(defaults.appearance);
                for (int i = 3; i < 7; ++i)
                    setSlider(i, defaults.*fields[i]);
                check(169, defaults.reflections);
                check(170, defaults.squircleIcons);
                queuePreview(h);
                break;
            case Panel::Apps:
                defaults.resetPins();
                draft = std::move(defaults.pins);
                excluded.clear();
                panel.setPins(draft.size());
                check(57, defaults.overflow);
                check(166, defaults.pinLock);
                select(211, int(defaults.folderClick));
                select(213, int(defaults.folderAction));
                select(215, int(defaults.folderSort));
                select(217, 1);
                syncFolder();
                check(18, defaults.compactMenu);
                check(58, defaults.trashHint);
                check(36, false);
                setSlider(7, Config::defaultRecent);
                fileLimit = defaults.recentFiles;
                syncLimit();
                break;
            case Panel::Interaction:
                check(34, defaults.names);
                check(200, defaults.hoverPreviews);
                check(201, defaults.peek);
                check(202, defaults.middleLaunch);
                check(203, defaults.middleClose);
                select(205, int(defaults.singleWindowClick));
                select(161, int(std::find(std::begin(previews), std::end(previews), defaults.previewDelay) -
                                std::begin(previews)));
                check(164, defaults.wheel);
                check(165, defaults.dragSwitch);
                panel.setShortcut(defaults.shortcut);
                check(155, defaults.digits);
                syncHover();
                break;
            case Panel::Lab:
                check(59, defaults.genie);
                check(168, defaults.progress);
                check(218, defaults.folderGrid);
                select(230, std::clamp(defaults.folderGridCols, 2, 5) - 2);
                select(232, std::clamp(defaults.folderGridOrder, 0, 1));
                syncFolderGrid();
                check(219, defaults.appLibrary);
                break;
            default:
                break;
            }
            syncEdge();
            refreshSummaries(h);
            RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        };
        if (id == 101 && m == WM_COMMAND && LOWORD(w) >= 60 && LOWORD(w) <= 68 && HIWORD(w) == EN_KILLFOCUS) {
            int i = LOWORD(w) - 60;
            BOOL valid{};
            int value = int(GetDlgItemInt(h, 60 + i, &valid, FALSE));
            if (valid && send(60 + i, EM_GETMODIFY)) {
                send(20 + i, TBM_SETPOS, TRUE, value);
                SendMessageW(h, WM_HSCROLL, TB_THUMBPOSITION, LPARAM(GetDlgItem(h, 20 + i)));
            } else if (i == 8)
                syncLimit();
            else
                readout(i);
            panel.setDirty(modified(h));
            return TRUE;
        }
        if (m == WM_HSCROLL && l) {
            if (GetDlgCtrlID(HWND(l)) == 17) {
                InvalidateRect(HWND(l), nullptr, FALSE);
                int display = selected(12);
                if (display >= 0 && IsWindowEnabled(HWND(l)))
                    previewEdge(h, display == int(monitors.size()) ? cfg.monitor : monitors.at(display),
                                selected(13), int(send(17, TBM_GETPOS)));
                refreshSummaries(h);
                panel.setDirty(modified(h));
                return TRUE;
            }
            int i = GetDlgCtrlID(HWND(l)) - 20;
            if (i == 8) {
                fileLimit = int(send(28, TBM_GETPOS));
                if (fileLimit == send(27, TBM_GETPOS))
                    fileLimit = 8;
                syncLimit();
                panel.setDirty(modified(h));
                return TRUE;
            }
            if (i == 7)
                syncLimit();
            if (i < 0 || i > 7)
                return FALSE;
            if (i == 0 && LOWORD(w) != TB_ENDTRACK && IsDlgButtonChecked(h, 35))
                CheckDlgButton(h, 35, BST_UNCHECKED);
            InvalidateRect(HWND(l), nullptr, FALSE);
            readout(i);
            if (i < 7)
                queuePreview(h);
            panel.setDirty(modified(h));
            return TRUE;
        }
        if (m == WM_CTLCOLORLISTBOX || m == WM_CTLCOLOREDIT || m == WM_CTLCOLORSTATIC ||
            m == WM_CTLCOLORBTN) {
            auto& c = panel.theme();
            auto color = m == WM_CTLCOLOREDIT ? c.control : c.paper;
            SetTextColor(HDC(w), c.text);
            SetBkColor(HDC(w), color);
            SetDCBrushColor(HDC(w), color);
            return INT_PTR(GetStockObject(DC_BRUSH));
        }
        if (id == 103 && m == Catalog::loaded) {
            catalog.complete(h, w);
            return TRUE;
        }
        if (id == 103 && m == WM_TIMER && w == Catalog::loadIcons) {
            catalog.visible(h);
            return TRUE;
        }
        if (id == 103 && m == Panel::editRowMsg) {
            int listIndex = int(w);
            if (listIndex < 0 || listIndex >= int(send(50, LB_GETCOUNT)))
                return TRUE;
            auto& entry = catalog.row(listIndex);
            Config preview = cfg;
            preview.pins.clear();
            for (const auto& e : catalog.entries)
                if (e.checked)
                    preview.pins.push_back(e.pin);
            Dialog editor{preview};
            editor.parentStyle = panel.appearance();
            editor.pin = entry.pin;
            int targetDialog = integration::isWeb(entry.pin.path) ? 105 : 102;
            if (editor.open(h, targetDialog))
                catalog.updateRow(h, listIndex, std::move(editor.pin));
            return TRUE;
        }
        if (m == WM_DRAWITEM && w == 50) {
            catalog.draw(*reinterpret_cast<DRAWITEMSTRUCT*>(l), panel);
            return TRUE;
        }
        if (m == WM_DRAWITEM && w == 55) {
            auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
            if (d.itemID < blacklistRows.size()) {
                auto& row = blacklistRows[d.itemID];
                panel.drawListRow(d, row.icon ? row.icon->image : nullptr, row.name, row.path, L"",
                                  (d.itemState & ODS_SELECTED) != 0, false, false);
            }
            return TRUE;
        }
        auto loadControls = [&] {
            populateCombos(true);
            panel.setShortcut(cfg.shortcut);
            syncFolder();
            CheckDlgButton(h, 200, cfg.hoverPreviews);
            CheckDlgButton(h, 201, cfg.peek);
            CheckDlgButton(h, 202, cfg.middleLaunch);
            CheckDlgButton(h, 203, cfg.middleClose);
            syncHover();
            CheckDlgButton(h, 155, cfg.digits);
            CheckDlgButton(h, 164, cfg.wheel);
            CheckDlgButton(h, 165, cfg.dragSwitch);
            CheckDlgButton(h, 166, cfg.pinLock);
            CheckDlgButton(h, 168, cfg.progress);
            CheckDlgButton(h, 169, cfg.reflections);
            CheckDlgButton(h, 170, cfg.squircleIcons);
            CheckDlgButton(h, 218, cfg.folderGrid);
            syncFolderGrid();
            CheckDlgButton(h, 219, cfg.appLibrary);
            CheckDlgButton(h, 16, (cfg.appearance & 2) != 0);
            draft = cfg.pins;
            excluded = cfg.excluded;
            panel.setPins(draft.size());
            sliders();
            CheckDlgButton(h, 34, cfg.names);
            CheckDlgButton(h, 59, cfg.genie);
            CheckDlgButton(h, 58, cfg.trashHint);
            CheckDlgButton(h, 18, cfg.compactMenu);
            CheckDlgButton(h, 57, cfg.overflow);
            CheckDlgButton(h, 36, integration::desktopBinHidden());
            CheckDlgButton(h, 11, cfg.edge);
            syncEdge();
            CheckDlgButton(h, 30, cfg.motion);
            CheckDlgButton(h, 31, cfg.eco);
            CheckDlgButton(h, 32, startup());
            if (panel.appearance() != cfg.appearance)
                panel.applyStyle(cfg.appearance);
            SetDlgItemTextW(h, 196, cfg.file.c_str());
            library_categories::Overrides libOv;
            if (library_categories::loadFromFile(libOv)) {
                wstring status = libOv.hiddenCount() > 0
                    ? i18n::fmt(L"当前：自定义分类（{0} 个分组，{1} 个应用，隐藏 {2} 项）",
                                {std::to_wstring(libOv.groupCount()), std::to_wstring(libOv.mappedCount()),
                                 std::to_wstring(libOv.hiddenCount())})
                    : i18n::fmt(L"当前：自定义分类（{0} 个分组，{1} 个应用）",
                                {std::to_wstring(libOv.groupCount()), std::to_wstring(libOv.mappedCount())});
                SetDlgItemTextW(h, 228, status.c_str());
            } else {
                SetDlgItemTextW(h, 228, i18n::tr(L"当前：内置默认分类（8 个分组）"));
            }
            savedControls = controls(h);
            panel.setDirty(false);
        };
        auto saveControls = [&] {
            bool hide = IsDlgButtonChecked(h, 36), oldHide = integration::desktopBinHidden();
            if (hide && !integration::ensureBin(draft)) {
                confirm(h, panel.appearance(), i18n::tr(L"设置未保存"),
                        i18n::tr(L"固定项已满。请先取消固定一个项目，再隐藏桌面回收站。"), i18n::tr(L"知道了"), L"", true,
                        false);
                return false;
            }
            panel.setPins(draft.size());
            int display = selected(12);
            const auto& monitor = display == int(monitors.size()) ? cfg.monitor : monitors.at(display);
            auto look = visual(h);
            layoutChanged = cfg.mode != Mode(selected(10)) || cfg.edge != bool(IsDlgButtonChecked(h, 11)) ||
                            !cfg.sameLayout(look) || cfg.monitor != monitor || cfg.blur != look.blur ||
                            cfg.eco != bool(IsDlgButtonChecked(h, 31)) || cfg.excluded != excluded ||
                            cfg.recentFiles != fileLimit || draft != cfg.pins ||
                            cfg.recent != int(send(27, TBM_GETPOS));
            Config next = cfg;
            static_cast<DockVisual&>(next) = look;
            next.recent = int(send(27, TBM_GETPOS));
            next.recentFiles = fileLimit;
            next.names = IsDlgButtonChecked(h, 34);
            next.genie = IsDlgButtonChecked(h, 59);
            next.trashHint = IsDlgButtonChecked(h, 58);
            next.compactMenu = IsDlgButtonChecked(h, 18);
            next.shortcut = panel.shortcut();
            next.previewDelay = previews[selected(161)];
            next.edgeDelay = edges[selected(163)];
            next.digits = IsDlgButtonChecked(h, 155);
            next.wheel = IsDlgButtonChecked(h, 164);
            next.dragSwitch = IsDlgButtonChecked(h, 165);
            next.pinLock = IsDlgButtonChecked(h, 166);
            next.progress = IsDlgButtonChecked(h, 168);

            next.hoverPreviews = IsDlgButtonChecked(h, 200);
            next.peek = IsDlgButtonChecked(h, 201);
            next.middleLaunch = IsDlgButtonChecked(h, 202);
            next.middleClose = IsDlgButtonChecked(h, 203);
            next.singleWindowClick = SingleWindowClick(selected(205));
            next.folderClick = FolderClick(selected(211));
            next.folderAction = FolderAction(selected(213));
            next.folderSort = FolderSort(selected(215));
            next.folderLimit = folderLimits[std::clamp(selected(217), 0, 3)];
            next.folderGrid = IsDlgButtonChecked(h, 218);
            next.folderGridCols = std::clamp(selected(230) + 2, 2, 5);
            next.folderGridOrder = std::clamp(selected(232), 0, 1);
            next.appLibrary = IsDlgButtonChecked(h, 219);
            next.overflow = IsDlgButtonChecked(h, 57);
            layoutChanged |= next.overflow != cfg.overflow || next.shortcut != cfg.shortcut ||
                             cfg.edgeDelay != next.edgeDelay || cfg.progress != next.progress ||
                             cfg.reflections != next.reflections || cfg.squircleIcons != next.squircleIcons ||
                             cfg.appLibrary != next.appLibrary;
            next.pins = draft;
            next.excluded = excluded;
            next.mode = Mode(selected(10));
            next.language = std::clamp(selected(19), 0, i18n::languageCount - 1);
            layoutChanged |= next.language != cfg.language;
            next.monitor = monitor;
            next.appearance = panel.appearance();
            next.edge = IsDlgButtonChecked(h, 11);
            next.edgeWidth = int(send(17, TBM_GETPOS));
            next.motion = IsDlgButtonChecked(h, 30);
            next.eco = IsDlgButtonChecked(h, 31);
            if ((next.size != cfg.size || next.gap != cfg.gap || next.side != cfg.side ||
                 next.adaptive != cfg.adaptive || next.monitor != cfg.monitor || next.recent != cfg.recent ||
                 next.overflow != cfg.overflow || next.appLibrary != cfg.appLibrary ||
                 next.pins.size() > cfg.pins.size()) &&
                !Layout::confirm(h, next))
                return false;
            if (!next.save()) {
                confirm(h, panel.appearance(), i18n::tr(L"设置未保存"),
                        i18n::tr(L"无法写入 PrismDock.ini。请检查文件夹的写入权限，再次点击保存。"), i18n::tr(L"知道了"), L"",
                        true, false);
                return false;
            }
            bool enable = IsDlgButtonChecked(h, 32);
            if (hide != oldHide && !integration::setDesktopBinHidden(hide)) {
                cfg.save();
                panel.note(i18n::tr(L"无法更改桌面回收站"));
                return false;
            }
            if (enable != startup() && !startup(true, enable)) {
                if (hide != oldHide)
                    integration::setDesktopBinHidden(oldHide);
                cfg.save();
                panel.note(i18n::tr(L"无法更改开机启动设置"));
                return false;
            }
            cfg = std::move(next);
            i18n::set(cfg.language);
            savedControls = controls(h);
            panel.setDirty(false);
            return true;
        };
        if (m == WM_INITDIALOG) {
            if (id == 104) {
                blacklistRows.clear();
                for (auto& path : excluded) {
                    blacklistRows.push_back(makeBlacklistRow(path));
                    send(55, LB_ADDSTRING, 0, LPARAM(blacklistRows.back().name.c_str()));
                }
                EnableWindow(GetDlgItem(h, 57), FALSE);
            } else if (id == 103) {
                catalog.init(h, cfg.pins, panel.listRowHeight());
            } else if (id == 102 || id == 105) {
                initializing = true;
                if (id == 105) {
                    send(44, EM_SETLIMITTEXT, 8190);
                    send(44, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"https://example.com（可直接输入域名）")));
                    send(40, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"留空使用网站域名")));
                    send(41, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"留空使用默认网页图标")));
                    SetDlgItemTextW(h, 44, pin.path.c_str());
                } else {
                    send(40, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"留空使用默认名称")));
                    send(41, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"留空使用默认图标")));
                    send(176, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"以应用支持的命令行格式输入")));
                    send(177, EM_SETCUEBANNER, FALSE, LPARAM(i18n::tr(L"留空使用系统默认目录")));
                    SetDlgItemTextW(h, 175, pin.path.c_str());
                    SetDlgItemTextW(h, 176, pin.arguments.c_str());
                    SetDlgItemTextW(h, 177, pin.directory.c_str());
                }
                SetDlgItemTextW(h, 40, pin.name.c_str());
                SetDlgItemTextW(h, 41, pin.icon.c_str());
                initializing = false;
                refreshPreview(true);
            } else {
                loadControls();
                refreshSummaries(h);
            }
            return TRUE;
        }
        if (m != WM_COMMAND)
            return FALSE;
        int k = LOWORD(w);
        if ((id == 102 || id == 105) && !initializing && HIWORD(w) == EN_CHANGE) {
            if (k == 44 || k == 175 || k == 176)
                panel.setError(0, L"");
            if (k == 40)
                refreshPreview(false);
            else if (k == 41 || k == 44 || k == 175 || k == 177)
                SetTimer(h, editorPreviewTimer, 120, nullptr);
            return TRUE;
        }
        if (id == 103) {
            if (k == 51 && HIWORD(w) == EN_CHANGE && catalog.list)
                catalog.filter(h);
            if (k == 52)
                catalog.filter(h);
            if (k == 50 && HIWORD(w) == LBN_SELCHANGE)
                catalog.sync(h);
            if (k == 58) {
                Config preview = cfg;
                preview.pins.clear();
                for (const auto& e : catalog.entries)
                    if (e.checked)
                        preview.pins.push_back(e.pin);
                Dialog editor{preview};
                editor.parentStyle = panel.appearance();
                editor.deferredSave = true;
                if (editor.open(h, 105))
                    catalog.addPin(h, std::move(editor.pin));
            }
        }
        if (id == 104) {
            if (k == 55 && HIWORD(w) == LBN_SELCHANGE)
                EnableWindow(GetDlgItem(h, 57), send(55, LB_GETCURSEL) >= 0);
            if (k == 56) {
                auto path = choose(h);
                if (!path.empty()) {
                    auto icon = integration::load(Pin{path});
                    path = icon->target;
                    if (std::none_of(excluded.begin(), excluded.end(),
                                     [&](auto& p) { return !_wcsicmp(p.c_str(), path.c_str()); })) {
                        excluded.push_back(path);
                        blacklistRows.push_back(makeBlacklistRow(path));
                        auto idx = send(55, LB_ADDSTRING, 0, LPARAM(blacklistRows.back().name.c_str()));
                        send(55, LB_SETCURSEL, idx);
                        EnableWindow(GetDlgItem(h, 57), TRUE);
                    }
                }
            }
            if (k == 57) {
                int i = int(send(55, LB_GETCURSEL));
                if (i >= 0 && i < int(excluded.size())) {
                    excluded.erase(excluded.begin() + i);
                    blacklistRows.erase(blacklistRows.begin() + i);
                    send(55, LB_DELETESTRING, i);
                    int nextCount = int(excluded.size());
                    if (nextCount > 0)
                        send(55, LB_SETCURSEL, std::min(i, nextCount - 1));
                    EnableWindow(GetDlgItem(h, 57), nextCount > 0);
                }
            }
        }
        if (id == 101) {
            if (k >= 180 && k <= 183) {
                struct Preset {
                    int opacity, bend, blur, tint;
                    bool reflections;
                };
                static constexpr Preset presets[] = {{94, 36, 6, 14, true},
                                                     {96, 7, 20, 44, false},
                                                     {72, 3, 2, 9, false},
                                                     {100, 0, 0, 95, false}};
                const auto& preset = presets[k - 180];
                setSlider(3, preset.opacity);
                setSlider(4, preset.bend);
                setSlider(5, preset.blur);
                setSlider(6, preset.tint);
                CheckDlgButton(h, 169, preset.reflections);
                queuePreview(h);
            }
            if (k == 191) {
                auto path = chooseBackup(h);
                if (!path.empty()) {
                    if (cfg.exportTo(path))
                        panel.note(i18n::tr(L"已导出配置"));
                    else
                        confirm(h, panel.appearance(), i18n::tr(L"无法导出配置"),
                                i18n::tr(L"请确认 PrismDock.ini 已保存，并选择另一个可写入的路径。"), i18n::tr(L"知道了"), L"",
                                true, false);
                }
            }
            if (k == 193) {
                auto cf = configFilter();
                auto path = choose(h, false, &cf);
                if (path.empty())
                    return TRUE;
                Config next;
                next.file = std::move(path);
                if (!next.load(true)) {
                    confirm(h, panel.appearance(), i18n::tr(L"配置文件无效"),
                            i18n::tr(L"无法读取有效的 [Prism] 配置。请选择 PrismDock 导出的 INI 文件。"), i18n::tr(L"知道了"),
                            L"", true, false);
                    return TRUE;
                }
                if (integration::desktopBinHidden() && !integration::ensureBin(next.pins)) {
                    confirm(h, panel.appearance(), i18n::tr(L"无法导入配置"),
                            i18n::tr(L"固定项已满，无法为已隐藏的桌面回收站保留位置。"), i18n::tr(L"知道了"), L"", true, false);
                    return TRUE;
                }
                wstring message = i18n::tr(L"导入将覆盖当前 PrismDock.ini，并立即刷新程序坞。");
                if (modified(h))
                    message += wstring(L"\n") + i18n::tr(L"设置窗口中未保存的更改也将被替换。");
                if (!confirm(h, panel.appearance(), i18n::tr(L"导入并覆盖配置？"), message, i18n::tr(L"导入并覆盖"), i18n::tr(L"取消"),
                             true, true))
                    return TRUE;
                next.file = cfg.file;
                if (!next.save()) {
                    confirm(h, panel.appearance(), i18n::tr(L"无法导入配置"),
                            i18n::tr(L"无法写入 PrismDock.ini。请检查配置目录的写入权限。"), i18n::tr(L"知道了"), L"", true,
                            false);
                    return TRUE;
                }
                cfg = std::move(next);
                i18n::set(cfg.language);
                KillTimer(h, previewTimer);
                previewQueued = false;
                loadControls();
                panel.retranslate();
                panel.note(i18n::tr(L"已导入并应用配置"));
                SendMessageW(GetWindow(h, GW_OWNER), imported, 0, LPARAM(h));
            }
            if (k == 195) {
                if (!integration::openFileLocation(cfg.file) &&
                    INT_PTR(ShellExecuteW(h, L"open", cfg.file.parent_path().c_str(), nullptr, nullptr,
                                          SW_SHOWNORMAL)) <= 32)
                    panel.note(i18n::tr(L"无法打开配置目录"));
            }
            auto updateLibraryStatus = [&] {
                library_categories::Overrides libOv;
                if (library_categories::loadFromFile(libOv)) {
                    wstring status = libOv.hiddenCount() > 0
                        ? i18n::fmt(L"当前：自定义分类（{0} 个分组，{1} 个应用，隐藏 {2} 项）",
                                    {std::to_wstring(libOv.groupCount()), std::to_wstring(libOv.mappedCount()),
                                     std::to_wstring(libOv.hiddenCount())})
                        : i18n::fmt(L"当前：自定义分类（{0} 个分组，{1} 个应用）",
                                    {std::to_wstring(libOv.groupCount()), std::to_wstring(libOv.mappedCount())});
                    SetDlgItemTextW(h, 228, status.c_str());
                } else {
                    SetDlgItemTextW(h, 228, i18n::tr(L"当前：内置默认分类（8 个分组）"));
                }
            };
            if (k == 225) {
                auto items = collectLibraryCatalog();
                if (items.empty()) {
                    panel.note(i18n::tr(L"未扫描到可分类的应用"));
                } else {
                    wstring prompt = library_categories::buildAgentPrompt(items);
                    if (library_categories::copyTextToClipboard(h, prompt))
                        panel.note(i18n::fmt(L"已复制 AI 分类提示词（含 {0} 个应用）", {std::to_wstring(items.size())}));
                    else
                        panel.note(i18n::tr(L"无法写入剪贴板"));
                }
            }
            if (k == 226) {
                wstring clip;
                if (!library_categories::readTextFromClipboard(h, clip)) {
                    panel.note(i18n::tr(L"剪贴板为空或不包含文本"));
                } else {
                    auto ov = library_categories::parse(clip);
                    if (ov.empty()) {
                        panel.note(i18n::tr(L"剪贴板中未检测到有效的分组配置"));
                    } else if (library_categories::saveToFile(ov)) {
                        updateLibraryStatus();
                        wstring msg = ov.hiddenCount() > 0
                            ? i18n::fmt(L"已导入 {0} 个分组、{1} 个应用（隐藏 {2} 项）",
                                        {std::to_wstring(ov.groupCount()), std::to_wstring(ov.mappedCount()),
                                         std::to_wstring(ov.hiddenCount())})
                            : i18n::fmt(L"已导入 {0} 个分组、{1} 个应用",
                                        {std::to_wstring(ov.groupCount()), std::to_wstring(ov.mappedCount())});
                        panel.note(msg);
                    } else {
                        panel.note(i18n::tr(L"无法写入自定义分类文件"));
                    }
                }
            }
            if (k == 227) {
                if (library_categories::removeFile()) {
                    updateLibraryStatus();
                    panel.note(i18n::tr(L"已恢复内置默认分类"));
                } else {
                    updateLibraryStatus();
                    panel.note(i18n::tr(L"当前已使用内置默认分类"));
                }
            }
            if (k == 35)
                readout(0);
            if (((k == 13 || k == 14) && HIWORD(w) == CBN_SELCHANGE) ||
                ((k == 35 || k == 169 || k == 170) && HIWORD(w) == BN_CLICKED))
                queuePreview(h);
            if (k == 39)
                resetPage();
            if (k == 54) {
                Dialog editor{cfg};
                editor.parentStyle = panel.appearance();
                editor.excluded = excluded;
                if (editor.open(h, 104))
                    excluded = std::move(editor.excluded);
            }
            if (k == 45) {
                Config preview = cfg;
                preview.pins = draft;
                Dialog editor{preview};
                editor.parentStyle = panel.appearance();
                editor.deferredSave = true;
                if (editor.open(h, 105)) {
                    draft.push_back(std::move(editor.pin));
                    panel.setPins(draft.size());
                    panel.note(i18n::tr(L"已添加到草稿，点击保存后生效"));
                }
            }
            if (k == 37) {
                Config preview = cfg;
                preview.pins = draft;
                Dialog picker{preview};
                picker.parentStyle = panel.appearance();
                if (picker.open(h, 103)) {
                    draft = std::move(picker.selectedPins);
                    auto count = i18n::fmt(L"保存后固定 {0} 项", {std::to_wstring(draft.size())});
                    panel.setPins(draft.size());
                    panel.note(count);
                }
            }
            if (k == 38) {
                if (confirm(h, panel.appearance(), i18n::tr(L"重置固定项"),
                            i18n::tr(L"将固定项恢复为默认列表？\n当前自定义的固定应用和网页将被替换，点击保存后生效。"),
                            i18n::tr(L"重置"), i18n::tr(L"取消"), true, true)) {
                    Config defaults;
                    defaults.resetPins();
                    draft = defaults.pins;
                    panel.setPins(draft.size());
                    panel.note(i18n::tr(L"保存后恢复默认固定项"));
                }
            }
            if (k == 10 || k == 11) {
                syncEdge();
                InvalidateRect(GetDlgItem(h, 110), nullptr, FALSE);
            }
            if (k == 200)
                syncHover();
            if (k == 211 && HIWORD(w) == CBN_SELCHANGE)
                syncFolder();
            if (k == 218)
                syncFolderGrid();
            if (k == 19 && HIWORD(w) == CBN_SELCHANGE) {
                i18n::set(selected(19));
                populateCombos(false);
                readout(0);
                panel.setPins(draft.size());
                panel.retranslate();
            }
        }
        if (id == 102 || id == 105) {
            if (k == 42) {
                auto icf = iconFilter();
                auto s = choose(h, false, &icf);
                if (!s.empty())
                    SetDlgItemTextW(h, 41, s.c_str());
            }
            if (k == 43) {
                SetDlgItemTextW(h, 40, L"");
                SetDlgItemTextW(h, 41, L"");
            }
            if (id == 102 && k == 171 && HIWORD(w) == BN_CLICKED)
                panel.showAdvanced(!IsWindowVisible(GetDlgItem(h, 175)));
            if (id == 102 && (k == 178 || k == 179)) {
                auto path = choose(h, k == 179);
                if (!path.empty())
                    SetDlgItemTextW(h, k == 178 ? 175 : 177, path.c_str());
            }
        }
        if (k == IDCANCEL) {
            if (id == 101 && l == 0 && panel.goBack())
                return TRUE;
            cancel(h);
            return TRUE;
        }
        if (k == IDOK) {
            if (id == 104) {
                EndDialog(h, IDOK);
                return TRUE;
            }
            if (id == 103) {
                if (catalog.task && catalog.task->indices.empty())
                    return TRUE;
                catalog.sync(h);
                for (auto& e : catalog.entries)
                    if (e.checked)
                        selectedPins.push_back(e.pin);
                if (selectedPins.empty() || selectedPins.size() > 256)
                    return TRUE;
            } else if (id == 102 || id == 105) {
                auto next = readEditor();
                if (id == 105) {
                    if (integration::webHost(next.path).empty()) {
                        panel.setError(44, i18n::tr(L"请输入有效的网址，例如 https://example.com"));
                        SetFocus(GetDlgItem(h, 44));
                        return TRUE;
                    }
                    auto key = integration::pinKey(Pin{next.path});
                    for (auto& other : cfg.pins)
                        if (other.path != pin.path && integration::pinKey(other) == key) {
                            panel.setError(44, i18n::tr(L"该网页已经固定在程序坞中"));
                            SetFocus(GetDlgItem(h, 44));
                            return TRUE;
                        }
                    if (pin.path.empty() && cfg.pins.size() >= 256) {
                        panel.setError(44, i18n::tr(L"最多可固定 256 项，请先移除部分项目"));
                        SetFocus(GetDlgItem(h, 44));
                        return TRUE;
                    }
                    panel.setError(0, L"");
                    if (next.name.empty())
                        next.name = integration::webHost(next.path);
                } else {
                    auto key = integration::pinKey(next);
                    if (next.path.empty() ||
                        (key != integration::pinKey(pin) &&
                         std::any_of(cfg.pins.begin(), cfg.pins.end(),
                                     [&](auto& other) { return integration::pinKey(other) == key; }))) {
                        panel.showAdvanced(true);
                        panel.setError(175, i18n::tr(next.path.empty() ? L"请输入目标路径"
                                                                      : L"相同目标和启动参数的项目已固定"));
                        SetFocus(GetDlgItem(h, 175));
                        return TRUE;
                    }
                }
                pin = std::move(next);
            } else {
                if (!saveControls())
                    return TRUE;
            }
            finish(h, IDOK);
        }
        if (id == 101 && k != IDCANCEL && k != IDOK) {
            refreshSummaries(h);
            panel.setDirty(modified(h));
        }
        return TRUE;
    }
};
} // namespace settings
