#include "panel.h"
#include "core/hotkey.h"
#include "prism_version.h"
#include <uxtheme.h>

namespace settings {
using surface::mix;
// Keep input and drawing in the same DPI-scaled coordinate space.
struct SliderTrack {
    int left, right, lo, hi, value;
    SliderTrack(HWND h, int inset) {
        RECT r{};
        GetClientRect(h, &r);
        left = inset;
        right = std::max(left + 1, int(r.right) - inset);
        lo = int(SendMessageW(h, TBM_GETRANGEMIN, 0, 0));
        hi = int(SendMessageW(h, TBM_GETRANGEMAX, 0, 0));
        value = int(SendMessageW(h, TBM_GETPOS, 0, 0));
    }
    int x(int v) const { return left + MulDiv(right - left, v - lo, std::max(1, hi - lo)); }
    void drag(HWND h, int cursor, bool finish) const {
        int next = lo + MulDiv(std::clamp(cursor, left, right) - left, hi - lo, right - left);
        // Hold the current integer just past the midpoint to avoid jitter on a boundary.
        float pitch = float(right - left) / (hi - lo);
        if (!finish && std::abs(cursor - x(value)) < .6f * pitch)
            return;
        if (next != value)
            SendMessageW(h, TBM_SETPOS, FALSE, next);
        if (finish || next != value)
            SendMessageW(GetParent(h), WM_HSCROLL, finish ? TB_THUMBPOSITION : TB_THUMBTRACK, LPARAM(h));
    }
};
RECT Panel::listEditRect(RECT itemRect) const {
    int mid = (itemRect.top + itemRect.bottom) / 2;
    int h = px(24), w = px(56);
    int right = itemRect.right - px(44);
    return {right - w, mid - h / 2, right, mid + h / 2};
}
void Panel::drawListRow(DRAWITEMSTRUCT& d, HICON icon, const wstring& title, const wstring& subtitle,
                        const wstring& badge, bool checked, bool hasCheckbox, bool hasEdit) const {
    if (d.itemID == UINT(-1))
        return;
    auto r = d.rcItem;
    auto& c = colors;
    HDC dc{};
    auto buffer = BeginBufferedPaint(d.hDC, &r, BPBF_TOPDOWNDIB, nullptr, &dc);
    if (!buffer)
        dc = d.hDC;
    auto solid = c;
    solid.acrylic = false;
    Paint p{dc, nullptr, solid, r};
    if (buffer)
        GetBufferedPaintBits(buffer, &p.bits, &p.pitch);
    p.fill(r, c.paper);
    if (checked) {
        auto mark = r;
        InflateRect(&mark, -px(4), -px(2));
        p.fill(mark, mix(c.paper, c.accent, c.dark ? .14f : .09f), px(7));
    }
    int iconSide = px(28);
    if (icon)
        DrawIconEx(dc, r.left + px(12), r.top + (r.bottom - r.top - iconSide) / 2, icon, iconSide, iconSide,
                   0, nullptr, DI_NORMAL);
    int rightBound = r.right - px(14);
    if (hasCheckbox) {
        int boxSide = px(20);
        int bx = r.right - px(14) - boxSide;
        int by = r.top + (r.bottom - r.top - boxSide) / 2;
        RECT check{bx, by, bx + boxSide, by + boxSide};
        p.fill(check, checked ? c.accent : c.muted, px(5));
        if (checked) {
            auto pen = CreatePen(PS_SOLID, std::max(1, px(2)), c.onAccent);
            auto old = SelectObject(dc, pen);
            MoveToEx(dc, check.left + px(5), check.top + px(10), nullptr);
            LineTo(dc, check.left + px(9), check.top + px(14));
            LineTo(dc, check.left + px(15), check.top + px(6));
            SelectObject(dc, old);
            DeleteObject(pen);
        } else {
            InflateRect(&check, -1, -1);
            p.fill(check, c.control, px(5) - 1);
        }
        rightBound = bx - px(10);
    }
    if (hasEdit) {
        auto edit = listEditRect(r);
        bool hovered = int(d.itemID) == hoverEditRow;
        auto border = hovered ? c.accent : c.border;
        auto face = hovered ? c.hover : c.control;
        p.fill(edit, border, px(5));
        InflateRect(&edit, -1, -1);
        p.fill(edit, face, px(5) - 1);
        p.text(edit, i18n::tr(L"编辑"), small, hovered ? c.accent : c.text, DT_CENTER);
        rightBound = edit.left - px(10);
    }
    RECT textRect{r.left + px(52), r.top + px(6), rightBound, r.bottom - px(6)};
    if (!badge.empty()) {
        SIZE badgeSz{};
        auto prevFont = SelectObject(dc, small);
        GetTextExtentPoint32W(dc, badge.c_str(), int(badge.size()), &badgeSz);
        SelectObject(dc, prevFont);
        int badgeW = std::clamp(int(badgeSz.cx) + px(10), px(44), px(140));
        RECT tag{textRect.right - badgeW, textRect.top, textRect.right, textRect.bottom};
        textRect.right = tag.left - px(8);
        p.text(tag, badge.c_str(), small, c.muted, DT_RIGHT);
    }
    if (textRect.right > textRect.left) {
        if (!subtitle.empty()) {
            RECT topLine{textRect.left, r.top + px(7), textRect.right, r.top + px(27)};
            RECT subLine{textRect.left, r.top + px(27), textRect.right, r.bottom - px(6)};
            p.text(topLine, title.c_str(), body, c.text);
            p.text(subLine, subtitle.c_str(), small, c.muted);
        } else {
            p.text(textRect, title.c_str(), body, c.text);
        }
    }
    if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
        auto focusRect = d.rcItem;
        InflateRect(&focusRect, -px(2), -px(2));
        DrawFocusRect(dc, &focusRect);
    }
    if (buffer) {
        BufferedPaintSetAlpha(buffer, nullptr, 255);
        EndBufferedPaint(buffer, TRUE);
    }
}
void Panel::draw(Paint& p) {
    auto dc = p.dc;
    static const wchar_t* headings[] = {L"常规",       L"布局与尺寸",   L"外观与材质", L"应用与文件",
                                        L"关于与更新", L"实验室",       L"交互与快捷键", L"配置与备份"};
    static_assert(std::size(headings) == All);
    auto& c = colors;
    if (sheet) {
        p.fill(p.clip, c.paper);
        if (sheetId == 106) {
            auto tone = warningSheet ? (c.dark ? RGB(255, 197, 128) : RGB(154, 65, 0)) : c.accent;
            p.fill(area(24, 24, 4, 22), tone, px(2));
            p.text(area(36, 20, baseWidth - 60, 28), sheetTitle.c_str(), heading, c.text);
            p.text(area(24, 60, baseWidth - 48, 92), sheetBody.c_str(), body, c.muted, DT_WORDBREAK);
            p.fill(area(24, 160, baseWidth - 48, 1), mix(c.paper, c.border, .7f));
            return;
        }
        p.text(area(24, 18, baseWidth - 48, 28), sheetTitle.c_str(), heading, c.text);
        p.text(area(24, 48, baseWidth - 48, 18), sheetSubtitle.c_str(), small, c.muted);
        if (sheetId == 102 || sheetId == 105) {
            auto card = area(24, 74, baseWidth - 48, 60);
            p.fill(card, c.border, px(8));
            InflateRect(&card, -1, -1);
            p.fill(card, c.control, px(8) - 1);
            if (previewIcon)
                DrawIconEx(dc, px(38), px(86), previewIcon, px(36), px(36), 0, nullptr, DI_NORMAL);
            auto titleColor = previewTitle.empty() ? c.muted : c.text;
            p.text(area(86, 84, baseWidth - 122, 22),
                   previewTitle.empty() ? i18n::tr(L"未命名项目") : previewTitle.c_str(), strong, titleColor);
            p.text(area(86, 106, baseWidth - 122, 18), previewDetail.c_str(), small, c.muted);
        }
        auto danger = c.dark ? RGB(255, 138, 128) : RGB(196, 43, 28);
        for (const auto& it : items) {
            if (!showsSheetItem(it.id))
                continue;
            if (it.kind == Field) {
                auto box = area(it.x, it.y, it.w, it.h);
                bool focused = GetFocus() == it.handle;
                bool errored = errorField == it.id && !errorText.empty();
                auto border = errored ? danger : focused ? c.accent : mix(c.border, c.muted, it.hover * .45f);
                p.fill(box, border, px(6));
                InflateRect(&box, -1, -1);
                p.fill(box, c.control, px(6) - 1);
                if (errored)
                    p.text(area(it.x, it.y + it.h + 4, it.w, 18), errorText.c_str(), small, danger);
            } else if (it.kind == List) {
                auto box = area(it.x, it.y, it.w, it.h);
                p.fill(box, c.border, px(8));
                InflateRect(&box, -1, -1);
                p.fill(box, c.paper, px(8) - 1);
            }
        }
        p.fill(area(24, baseHeight - 62, baseWidth - 48, 1), mix(c.paper, c.border, .7f));
        return;
    }
    p.fill(area(0, 0, baseWidth, baseHeight), c.rail);
    p.fill(area(railWidth, 0, baseWidth - railWidth, baseHeight), c.paper);
    p.fill(area(railWidth, 0, 1, baseHeight), c.border);
    p.fill(area(contentLeft, 480, contentWidth, 1), c.border);
    DrawIconEx(dc, px(24), px(32), logo, px(42), px(42), 0, nullptr, DI_NORMAL);
    p.text(area(77, 30, 134, 23), L"PrismDock", strong, c.text);
    p.text(area(77, 52, 134, 20), version, small, c.muted);
    p.fill(area(8, navY + 12, 3, 18), c.accent, px(2));
    if (subpage == Root) {
        backRect = {};
        parentCrumbRect = {};
        auto title = area(contentLeft, 17, 280, 42);
        p.text(title, i18n::tr(headings[page]), heading, c.text);
        if (page == Layout || page == Appearance || page == Apps)
            p.text(area(480, 17, 346, 42), i18n::tr(L"点击数值输入，双击滑块恢复参考值"), small, c.muted, DT_RIGHT);
    } else {
        backRect = area(contentLeft - 2, 23, 30, 30);
        if (backHover)
            p.fill(backRect, mix(c.paper, c.text, c.dark ? .12f : .08f), px(6));
        p.text(backRect, L"←", strong, backHover ? c.text : c.muted, DT_CENTER);

        const wchar_t* parentText = i18n::tr(headings[page]);
        const wchar_t* subText = i18n::tr(subpageTitle(subpage));
        const wchar_t* sepText = L"›";

        SIZE parentSz{}, subSz{}, sepSz{};
        auto prevFont = SelectObject(dc, heading);
        GetTextExtentPoint32W(dc, parentText, int(wcslen(parentText)), &parentSz);
        GetTextExtentPoint32W(dc, subText, int(wcslen(subText)), &subSz);
        SelectObject(dc, body);
        GetTextExtentPoint32W(dc, sepText, int(wcslen(sepText)), &sepSz);
        SelectObject(dc, prevFont);

        int startX = backRect.right + px(6);
        int maxRight = px(contentLeft + contentWidth);
        int sepPad = px(10);
        int availTotal = std::max(px(120), maxRight - startX);
        int subW = std::min<int>(subSz.cx + px(4), availTotal - px(64));
        int parentMaxW = std::max<int>(px(40), availTotal - subW - int(sepSz.cx) - 2 * sepPad);
        int parentW = std::min<int>(parentSz.cx + px(4), parentMaxW);

        RECT parentBox{startX, px(17), startX + parentW, px(59)};
        parentCrumbRect = {parentBox.left - px(4), px(22), parentBox.right + px(4), px(54)};
        if (parentCrumbHover)
            p.fill(parentCrumbRect, mix(c.paper, c.text, c.dark ? .10f : .06f), px(6));
        p.text(parentBox, parentText, heading, parentCrumbHover ? c.text : c.muted, DT_LEFT | DT_END_ELLIPSIS);

        RECT sepBox{parentBox.right, px(17), parentBox.right + sepSz.cx + 2 * sepPad, px(59)};
        p.text(sepBox, sepText, body, c.muted, DT_CENTER);

        RECT subBox{sepBox.right, px(17), maxRight, px(59)};
        p.text(subBox, subText, heading, c.text, DT_LEFT | DT_END_ELLIPSIS);
    }
    auto view = viewport();
    Paint bodyPaint = p;
    if (IntersectRect(&bodyPaint.clip, &p.clip, &view)) {
        if (p.bits)
            bodyPaint.bits += (bodyPaint.clip.top - p.clip.top) * p.pitch + bodyPaint.clip.left - p.clip.left;
        int saved = SaveDC(dc);
        IntersectClipRect(dc, view.left, view.top, view.right, view.bottom);
        drawPage(bodyPaint);
        RestoreDC(dc, saved);
    }
    drawScrollbar(p);
    if (dirty) {
        auto dirtyText = i18n::tr(L"有未保存更改");
        auto box = area(486, 492, 122, 38);
        SIZE sz{};
        auto prevFont = SelectObject(dc, small);
        GetTextExtentPoint32W(dc, dirtyText, int(wcslen(dirtyText)), &sz);
        SelectObject(dc, prevFont);
        int dotX = std::max<int>(box.left, box.right - std::min<int>(sz.cx, box.right - box.left - px(14)) - px(12));
        p.fill({dotX, px(508), dotX + px(6), px(514)}, c.accent, px(3));
        p.text(box, dirtyText, small, c.muted, DT_RIGHT);
    }
    p.text(area(18, 431, railWidth - 32, 50), status.c_str(), small, c.muted, DT_WORDBREAK);
}

void Panel::drawPage(Paint& p) {
    auto& c = colors;
    auto content = [&](int x, int y, int w, int h) {
        auto r = area(x, y, w, h);
        OffsetRect(&r, 0, pageOffset());
        return r;
    };
    auto divider = [&](int y) { p.fill(content(contentLeft, y, contentWidth, 1), mix(c.paper, c.border, .7f)); };
    if (page == General) {
        if (subpage == Root) {
            divider(220);
            divider(304);
            divider(412);
        } else if (subpage == SubEdge) {
            if (SendDlgItemMessageW(window, 10, CB_GETCURSEL, 0, 0) == 0) {
                auto noteBox = content(contentLeft, 242, contentWidth, 34);
                p.fill(noteBox, mix(c.paper, c.accent, c.dark ? .14f : .08f), px(7));
                InflateRect(&noteBox, -px(12), 0);
                p.text(noteBox, i18n::tr(L"当前为常驻显示模式，切换为自动隐藏或智能避让后生效"), small, c.muted);
            }
        }
    } else if (page == Layout) {
        divider(186);
    } else if (page == Appearance) {
        p.text(content(contentLeft, 71, 220, 28), i18n::tr(L"材质预设"), strong, c.text);
        p.text(content(486, 71, 340, 28), i18n::tr(L"即时预览，可继续微调"), small, c.muted, DT_RIGHT);
        divider(160);
        divider(492);
    } else if (page == Backup) {
        divider(134);
        divider(202);
    } else if (page == Apps) {
        if (subpage == Root) {
            divider(220);
            divider(304);
            divider(472);
            divider(534);
        }
    } else if (page == Interaction) {
        if (subpage == Root) {
            divider(214);
            p.text(content(contentLeft, 226, contentWidth, 24), i18n::tr(L"鼠标操作"), strong, c.text);
        } else if (subpage == SubShortcuts) {
            p.text(content(contentLeft, 74, contentWidth, 24), i18n::tr(L"全局快捷键"), strong, c.text);
            p.text(content(contentLeft, 200, 92, 34), i18n::tr(L"常用预设"), body, c.muted);
            divider(298);
            p.text(content(contentLeft, 310, 430, 24), i18n::tr(L"键盘操作速查"), strong, c.text);
            const wchar_t* labels[] = {L"再次按下  /  长按", L"程序坞方向键", L"展开文件夹后", L"Enter  /  Esc"};
            const wchar_t* actions[] = {L"选择下一项  /  加速连选，松开后停留", L"前后选择，支持循环切换",
                                        L"方向键 / Home / End 选择项目", L"打开选中项  /  收起程序坞或文件夹预览"};
            for (int i = 0; i < 4; i++) {
                p.text(content(contentLeft, 342 + i * 30, 200, 26), i18n::tr(labels[i]), body, c.muted);
                p.text(content(466, 342 + i * 30, 360, 26), i18n::tr(actions[i]), body, c.text);
            }
        }
    } else if (page == Lab) {
        p.text(content(contentLeft, 118, contentWidth, 26), i18n::tr(L"此功能处于实验阶段，运行很不稳定，不建议开启。"), body,
               c.dark ? RGB(255, 197, 128) : RGB(154, 65, 0));
        p.text(content(contentLeft, 146, contentWidth, 26),
               i18n::tr(L"开启后，单窗口应用会向图标收拢或从图标展开，可能出现闪烁或空白。"), small, c.muted);
        divider(184);
        p.text(content(contentLeft, 248, contentWidth, 25), i18n::tr(L"仅识别窗口标题中的数字，部分应用不提供，结果可能有误。"), small,
               c.muted);
        p.text(content(contentLeft, 273, contentWidth, 25), i18n::tr(L"不访问通知中心，不保存窗口标题。"), small, c.muted);
        divider(312);
        p.text(content(contentLeft, 460, contentWidth, 24),
               i18n::tr(L"每列按「固定文件夹」上限展开，并按图标位置自动向左右延伸。"), small, c.muted);
        divider(492);
        p.text(content(contentLeft, 626, contentWidth, 24),
               i18n::tr(L"粘贴到任意 AI Agent 自动自定义分组；本地 Agent 可直接写入配置文件。"), small, c.muted);
    } else if (page == About) {
        divider(138);
        DrawIconEx(p.dc, px(contentLeft), px(70) + pageOffset(), logo, px(56), px(56), 0, nullptr, DI_NORMAL);
        p.text(content(326, 70, 420, 32), L"PrismDock", heading, c.text);
        p.text(content(327, 102, 420, 22), L"Windows x64    ·    MIT License", body, c.muted);
        drawUpdateCard(p);
    }
}

void Panel::drawScrollbar(Paint& p) {
    if (!scrollLimit)
        return;
    auto track = scrollTrack();
    auto thumb = scrollThumb();
    int center = (track.left + track.right) / 2;
    int width = std::max(2, int(std::round(scale * (4 + 4 * thumbMotion))));
    if (thumbMotion > 0) {
        auto shade = mix(colors.paper, colors.border, .36f * thumbMotion);
        int opacity = colors.acrylic ? (colors.dark ? 170 : 205) : -1;
        p.fill({center - px(5), track.top, center + px(5), track.bottom}, shade, px(5), opacity);
    }
    auto ink = mix(colors.border, colors.muted, .52f + .37f * thumbMotion);
    if (thumbDrag)
        ink = mix(ink, colors.accent, .55f);
    int opacity = colors.acrylic ? 205 + int(38 * thumbMotion) : -1;
    p.fill({center - width / 2, thumb.top, center + (width + 1) / 2, thumb.bottom}, ink, width / 2, opacity);
}

void Panel::drawUpdateCard(Paint& p) {
    auto& c = colors;
    auto content = [&](int x, int y, int w, int h) {
        auto r = area(x, y, w, h);
        OffsetRect(&r, 0, pageOffset());
        return r;
    };
    auto danger = c.dark ? RGB(255, 138, 128) : RGB(196, 43, 28);
    auto success = c.dark ? RGB(63, 185, 80) : RGB(26, 127, 55);
    bool failed = updateProgress.phase == UpdateProgress::Failed ||
                  updateProgress.phase == UpdateProgress::CheckFailed;
    bool running = updateProgress.phase == UpdateProgress::Running;
    bool checking = updateProgress.phase == UpdateProgress::Checking;
    bool active = running || checking;

    auto card = content(contentLeft, 196, contentWidth, 216);
    auto border = failed ? mix(c.border, danger, .55f) : c.border;
    p.fill(card, border, px(10));
    InflateRect(&card, -1, -1);
    p.fill(card, mix(c.paper, c.control, c.dark ? .72f : .88f), px(10) - 1);

    p.text(content(272, 206, 390, 22), updateProgress.headline.c_str(), strong, failed ? danger : c.text);

    wstring badge;
    COLORREF badgeColor = c.muted;
    if (running && updateProgress.percent >= 0) {
        badge = std::to_wstring(updateProgress.percent) + L"%";
        badgeColor = c.accent;
    } else if (running) {
        badge = i18n::tr(L"进行中");
        badgeColor = c.accent;
    } else if (checking) {
        badge = i18n::tr(L"检查中");
        badgeColor = c.accent;
    } else if (updateProgress.phase == UpdateProgress::Available) {
        badge = i18n::tr(L"准备就绪");
        badgeColor = c.accent;
    } else if (updateProgress.phase == UpdateProgress::UpToDate) {
        badge = i18n::tr(L"已是最新");
        badgeColor = success;
    } else if (updateProgress.phase == UpdateProgress::Ahead) {
        badge = i18n::tr(L"开发版本");
    } else if (failed) {
        badge = i18n::tr(L"已中止");
        badgeColor = danger;
    } else {
        badge = i18n::tr(L"手动更新");
    }
    p.text(content(668, 206, 142, 22), badge.c_str(), small, badgeColor, DT_RIGHT);

    auto bar = content(272, 234, 538, 8);
    int barRadius = std::max(2, int(bar.bottom - bar.top) / 2);
    int barW = std::max<int>(1, bar.right - bar.left);
    p.fill(bar, mix(c.border, c.muted, .18f), barRadius);
    if (checking || (running && updateProgress.percent < 0)) {
        int segW = std::max(px(48), barW * 32 / 100);
        int pos = motionEnabled() ? int((barW + segW) * updatePulse) - segW : (barW - segW) / 2;
        RECT seg{std::max<int>(bar.left, bar.left + pos), bar.top,
                 std::min<int>(bar.right, bar.left + pos + segW), bar.bottom};
        if (seg.right > seg.left)
            p.fill(seg, c.accent, barRadius);
    } else if (running && updateProgress.percent >= 0) {
        float ratio = std::clamp(updateBarValue, 0.f, 1.f);
        int fillW = int(std::round(barW * ratio));
        if (fillW > 0) {
            fillW = std::max(fillW, std::min(barW, barRadius * 2));
            p.fill({bar.left, bar.top, bar.left + fillW, bar.bottom}, c.accent, barRadius);
        }
    } else if (updateProgress.phase == UpdateProgress::Failed) {
        float ratio = updateBarValue > 0.f ? std::clamp(updateBarValue, 0.f, 1.f) : 0.12f;
        int fillW = std::max(px(18), int(std::round(barW * ratio)));
        p.fill({bar.left, bar.top, std::min<int>(bar.right, bar.left + fillW), bar.bottom}, danger,
                   barRadius);
    } else if (updateProgress.phase == UpdateProgress::UpToDate) {
        p.fill(bar, mix(c.paper, success, c.dark ? .45f : .35f), barRadius);
    }

    p.text(content(272, 247, 538, 18), updateProgress.detail.c_str(), small, failed ? danger : c.muted);
    p.fill(content(272, 271, 538, 1), mix(c.paper, c.border, .65f));

    static constexpr const wchar_t* stepTitles[UpdateProgress::stepCount] = {
        L"获取校验清单", L"下载更新包", L"校验文件完整性", L"解压并核验版本", L"重启并替换程序"};
    static constexpr const wchar_t* stepDefaults[UpdateProgress::stepCount] = {
        L"连接 GitHub 读取 SHA256SUMS.txt 校验值",
        L"下载便携版压缩包并实时显示进度与速度",
        L"计算安装包 SHA-256 并与官方清单比对",
        L"提取 PrismDock.exe 并核验产品与版本号",
        L"安全退出旧版、替换文件并确认新版就绪"};

    for (int i = 0; i < UpdateProgress::stepCount; ++i) {
        int rowY = 278 + i * 25;
        auto state = updateProgress.steps[i];
        auto dot = content(272, rowY + 4, 16, 16);
        int dotRadius = std::max(2, int(dot.right - dot.left) / 2);
        wchar_t numBuf[2]{wchar_t(L'1' + i), L'\0'};
        if (state == UpdateProgress::Done) {
            p.fill(dot, success, dotRadius);
            p.text(dot, L"✓", small, RGB(255, 255, 255), DT_CENTER);
        } else if (state == UpdateProgress::Active) {
            p.fill(dot, c.accent, dotRadius);
            p.text(dot, numBuf, small, c.onAccent, DT_CENTER);
        } else if (state == UpdateProgress::Error) {
            p.fill(dot, danger, dotRadius);
            p.text(dot, L"×", small, RGB(255, 255, 255), DT_CENTER);
        } else {
            p.fill(dot, c.border, dotRadius);
            auto inner = dot;
            InflateRect(&inner, -1, -1);
            p.fill(inner, c.paper, std::max(1, dotRadius - 1));
            p.text(dot, numBuf, small, c.muted, DT_CENTER);
        }

        COLORREF titleColor = state == UpdateProgress::Error    ? danger
                              : state == UpdateProgress::Active ? c.text
                              : state == UpdateProgress::Done   ? c.text
                              : active                          ? c.muted
                                                                : mix(c.text, c.muted, .25f);
        p.text(content(296, rowY, 148, 24), i18n::tr(stepTitles[i]), small, titleColor);

        const wstring& customDetail = updateProgress.stepDetails[i];
        const wchar_t* desc = customDetail.empty() ? i18n::tr(stepDefaults[i]) : customDetail.c_str();
        COLORREF descColor = state == UpdateProgress::Error    ? danger
                             : state == UpdateProgress::Active ? c.accent
                                                               : c.muted;
        p.text(content(450, rowY, 360, 24), desc, small, descColor);
    }
}

void Panel::drawItem(Paint& p, Item& it) {
    auto dc = p.dc;
    auto h = it.handle;
    auto& c = colors;
    RECT r{};
    GetClientRect(h, &r);
    auto rect = r;
    int id = it.id;
    bool active = IsWindowEnabled(h), focus = GetFocus() == h;
    bool isButton = it.kind == Action || it.kind == Toggle || it.kind == Nav || it.kind == Entry;
    bool down = isButton && (SendMessageW(h, BM_GETSTATE, 0, 0) & BST_PUSHED);
    auto bg = it.kind == Nav ? c.rail : c.paper;
    auto ink = active ? c.text : mix(c.muted, c.paper, .28f);
    auto action = active ? c.accent : c.muted;
    float hover = active ? it.hover : 0.f;
    p.fill(r, bg);
    wchar_t caption[280]{};
    GetWindowTextW(h, caption, 280);
    auto box = [&](RECT a, int radius, COLORREF face, COLORREF line, int stroke = 1) {
        p.fill(a, line, radius);
        InflateRect(&a, -stroke, -stroke);
        p.fill(a, face, radius - stroke);
    };
    int mid = r.bottom / 2;
    switch (it.kind) {
    case Label: {
        static constexpr const wchar_t* help[] = {
            L"手动设置基准尺寸", L"相邻图标的距离", L"距工作区边缘",  L"玻璃整体可见度", L"边缘扭曲程度",
            L"背景模糊范围",     L"主题色覆盖程度", L"设为 0 可关闭", L"合计最多占用项数"};
        const wchar_t* detail = nullptr;
        if (!sheet) {
            if (id >= 120 && id <= 128)
                detail = help[id - 120];
            if (id == 160)
                detail = L"指针在图标上停留多久后展开预览";
            if (id == 210)
                detail = L"展开预览时，中键点击固定文件夹仍可直接打开目录";
            if (id == 212)
                detail = L"置底紧贴程序坞，可缩短鼠标移动距离";
            if (id == 214)
                detail = L"控制扇形快速浏览中目录项的排列顺序";
            if (id == 216)
                detail = L"屏幕空间不足时会自动减少实际显示数量";
            if (id == 162)
                detail = L"智能隐藏时，忽略快速划过屏幕边缘的操作";
            if (id == 130)
                detail = L"拖动滑块，在屏幕边缘预览范围";
            if (id == 116)
                detail = L"只影响最近使用，不影响固定项";
            if (id == 190)
                detail = L"导出上次保存的 PrismDock.ini";
            if (id == 192)
                detail = L"导入后覆盖当前配置并立即应用";
            if (id == 194)
                detail = L"在资源管理器中选中 PrismDock.ini";
            if (id == 110) {
                auto mode = SendDlgItemMessageW(window, 10, CB_GETCURSEL, 0, 0);
                detail = mode == 0   ? L"应用获得焦点时隐藏"
                         : mode == 1 ? L"窗口覆盖程序坞时隐藏"
                                     : L"全屏应用前自动隐藏";
            }
        }
        if (detail) {
            auto line = r;
            line.bottom = px(19);
            p.text(line, caption, body, ink);
            r.top = line.bottom;
            p.text(r, i18n::tr(detail), small, c.muted);
            break;
        }
        bool mutedLabel = id == 154 || id == 196 || (sheet && id == 53);
        p.text(r, caption, mutedLabel ? small : body, mutedLabel ? c.muted : ink);
        break;
    }
    case Number:
        InflateRect(&r, -px(1), 0);
        p.fill(r, mix(c.paper, c.accent, c.dark ? .13f : .075f), px(5));
        p.text(r, caption, body, action, DT_CENTER);
        break;
    case Field:
        break;
    case List:
        if (!emptyText.empty()) {
            InflateRect(&r, -px(24), 0);
            p.text(r, emptyText.c_str(), small, c.muted, DT_CENTER);
        }
        break;
    case Nav: {
        static constexpr const wchar_t* glyphs[] = {L"\uE154", L"\uE12C", L"\uE1DD", L"\uE0CF",
                                                    L"\uE0F9", L"\uE0D5", L"\uE28E", L"\uE0CF"};
        static_assert(std::size(glyphs) == All);
        float mark = it.mark;
        float wash = (down ? .13f : .075f) * hover;
        auto face = mix(mix(c.rail, c.text, wash), c.accent, mark * (c.dark ? .21f : .11f));
        InflateRect(&r, 0, -px(2));
        int alpha = c.dark ? 38 : 119;
        p.fill(r, face, px(8), c.acrylic ? alpha + int((255 - alpha) * (.36f * mark + wash)) : 255);
        p.text(area(10, 0, 34, 42), glyphs[id - 80], symbols, mix(c.muted, c.accent, mark), DT_CENTER);
        p.text(area(46, 0, 144, 42), caption, body, mix(ink, c.accent, mark));
        break;
    }
    case Entry: {
        auto baseFace = mix(c.paper, c.control, c.dark ? .72f : .88f);
        auto hoverFace = mix(c.control, c.highlight, down ? .92f : .55f);
        auto face = mix(baseFace, hoverFace, down ? 1.f : hover);
        auto line = focus ? c.accent : mix(c.border, c.muted, hover * .45f);
        RECT card = r;
        InflateRect(&card, 0, -px(1));
        box(card, px(8), face, line, focus ? 2 : 1);
        RECT titleBox{px(16), px(7), std::max<LONG>(px(16), r.right - px(42)), px(29)};
        p.text(titleBox, caption, strong, ink, DT_LEFT | DT_END_ELLIPSIS);
        auto sumIt = entrySummaries.find(id);
        if (sumIt != entrySummaries.end() && !sumIt->second.empty()) {
            RECT subBox{px(16), px(29), std::max<LONG>(px(16), r.right - px(42)), r.bottom - px(6)};
            p.text(subBox, sumIt->second.c_str(), small, c.muted, DT_LEFT | DT_END_ELLIPSIS);
        }
        RECT chev{r.right - px(34), 0, r.right - px(10), r.bottom};
        p.text(chev, L"›", heading, mix(c.muted, c.text, hover), DT_CENTER);
        break;
    }
    case Toggle: {
        RECT textArea = r;
        textArea.right = std::max<LONG>(textArea.left, r.right - px(58));
        if (!sheet && (id == 16 || id == 31 || id == 35 || id == 11 || id == 32 || id == 18 ||
                       id == 57 || id == 36 || id == 155 || (id >= 164 && id <= 166) || id == 168 ||
                       id == 169 || id == 170 || id == 200 || id == 202 || id == 218 || id == 219)) {
            auto line = textArea;
            line.bottom = px(20);
            p.text(line, caption, body, ink);
            line.top = line.bottom;
            line.bottom = r.bottom;
            p.text(line,
                   i18n::tr(id == 11    ? L"智能隐藏时，指针移到停靠边中央即可唤出"
                            : id == 155 ? L"唤出后按 1–9 打开前九个可见固定项"
                            : id == 164 ? L"在应用图标上滚动，按预览顺序切换同一应用的窗口"
                            : id == 165 ? L"停在图标中央半秒可切换窗口，拖到图标之间仍可固定"
                            : id == 166 ? L"防止拖动排序、拖出删除和拖入固定，仍可在菜单中管理"
                            : id == 169 ? L"图标放大时，附近的玻璃边缘会映出淡淡的图标色"
                            : id == 170 ? L"仅对无透明边的纯正方形图标应用连续圆角"
                            : id == 168 ? L"识别下载、复制等任务标题中的百分比，在图标下沿显示进度"
                            : id == 200 ? L"点击多窗口应用时可手动打开缩略图"
                            : id == 202 ? L"直接启动应用，能否新开窗口取决于应用本身"
                            : id == 218 ? L"多列展开固定文件夹，直接浏览并打开更多文件"
                            : id == 219 ? L"在程序坞末尾显示入口图标，点击打开全屏分类应用库"
                            : id == 57  ? L"优先减少最近项，仍放不下时在末尾显示更多菜单"
                            : id == 36  ? L"隐藏后会自动固定到程序坞，恢复桌面图标后可取消固定"
                            : id == 18  ? L"直接显示跳转列表，折叠程序坞选项"
                            : id == 32  ? L"登录 Windows 后自动启动 PrismDock"
                            : id == 16  ? ((style & 2) && !transparent ? L"系统未启用透明效果，当前使用实色"
                                                                       : L"为设置窗口使用半透明材质")
                            : id == 31  ? L"背景采样上限为 30 帧 / 秒，滑动仍跟随屏幕刷新率"
                                        : L"随屏幕和项目数量调整，拖动图标大小可切换为手动"),
                   small, c.muted);
        } else
            p.text(textArea, caption, body, ink);
        int w = px(42), hh = px(23), x = r.right - w - 1, y = mid - hh / 2;
        auto on = active ? c.accent : c.muted;
        auto face = mix(mix(c.control, c.hover, hover), on, it.mark);
        auto line = mix(c.muted, on, it.mark);
        box({x, y, x + w, y + hh}, hh / 2, face, line);
        int pad = px(down ? 3 : 4), d = hh - 2 * pad;
        int left = x + pad + int((w - hh) * it.mark + .5f);
        p.fill({left, y + pad, left + d, y + pad + d}, mix(c.muted, c.onAccent, it.mark), d / 2);
        break;
    }
    case Selector: {
        box(r, px(6), mix(c.control, c.hover, hover * .5f), focus ? action : c.border);
        rect.left += px(12);
        rect.right -= px(33);
        p.text(rect, caption, body, ink);
        rect.left = r.right - px(34);
        rect.right = r.right - px(6);
        p.text(rect, L"\uE06D", symbols, c.muted, DT_CENTER);
        break;
    }
    case Slider: {
        SliderTrack track(h, px(16));
        if (id == 17)
            mid = px(16);
        int center = track.x(track.value);
        bool pressed = GetCapture() == h;
        float emphasis = pressed || focus ? 1.f : hover;
        int half = px(3);
        auto rest = mix(c.border, c.muted, .14f);
        p.fill({track.left, mid - half, track.right, mid + half}, rest, half);
        if (center > track.left)
            p.fill({track.left, mid - half, center, mid + half}, action, half);
        int anchor = id == 28 ? track.hi : int(SendMessageW(h, TBM_GETTIC, 0, 0));
        for (int v = track.lo; v <= track.hi; ++v) {
            int x = track.x(v);
            if (id == 17) {
                static constexpr const wchar_t* labels[] = {L"窄", L"标准", L"宽"};
                if (v != track.value)
                    p.fill({x - px(2), mid - px(2), x + px(2), mid + px(2)},
                           v < track.value ? c.onAccent : c.muted, px(2));
                if (v < 3) {
                    UINT align = v == 0 ? DT_LEFT : v == 2 ? DT_RIGHT : DT_CENTER;
                    LONG lx = v == 0 ? r.left : v == 2 ? x - px(64) : x - px(44);
                    LONG rx = v == 0 ? x + px(64) : v == 2 ? r.right : x + px(44);
                    p.text({lx, px(30), rx, r.bottom}, i18n::tr(labels[v]), small,
                           v == track.value ? action : c.muted, align);
                }
                continue;
            }
            bool major = v == anchor;
            int width = major ? px(3) : 1;
            p.fill({x - width / 2, mid + px(major ? 9 : 12), x + (width + 1) / 2, mid + px(16)},
                   major ? action : mix(c.paper, c.muted, .48f), width / 2);
        }
        auto disc = [&](int radius, COLORREF color, int dy = 0) {
            p.fill({center - radius, mid - radius + dy, center + radius, mid + radius + dy}, color, radius);
        };
        int rad = px(9) + int(px(2) * emphasis);
        if (emphasis > 0)
            disc(rad + px(4), mix(c.paper, action, emphasis * .18f));
        disc(rad, mix(c.paper, c.text, .16f), px(2));
        disc(rad, action);
        disc(rad - px(3), pressed ? c.highlight : c.control);
        if (track.value == anchor)
            disc(px(2), action);
        break;
    }
    case Action: {
        if (id == 150 || id == 151 || id == 152) {
            bool recorder = id == 150;
            bool chosen = recorder ? recording : binding == (id == 151 ? hotkey::copilot : hotkey::space);
            auto face = mix(c.control, c.accent, chosen ? .13f : .045f * hover);
            box(r, px(7), face, chosen || focus ? c.accent : c.border);
            if (recorder &&
                ((!recording && binding) || (recording && wstring(caption).find(L" + ") != wstring::npos))) {
                auto capWidth = [&](const wstring& key) {
                    auto previous = SelectObject(dc, body);
                    SIZE size{};
                    GetTextExtentPoint32W(dc, key.c_str(), int(key.size()), &size);
                    SelectObject(dc, previous);
                    return std::max(px(34), px(20) + int(size.cx));
                };
                vector<wstring> keys;
                wstring value(caption);
                int width = -px(22);
                for (size_t start = 0; start < value.size();) {
                    size_t end = value.find(L" + ", start);
                    keys.push_back(value.substr(start, end - start));
                    width += capWidth(keys.back()) + px(22);
                    if (end == wstring::npos)
                        break;
                    start = end + 3;
                }
                if (width < r.right - px(10)) {
                    int x = (r.right - width) / 2;
                    for (auto& key : keys) {
                        int w = capWidth(key);
                        RECT cap{x, mid - px(15), x + w, mid + px(15)};
                        box(cap, px(5), c.paper, c.border);
                        p.text(cap, key.c_str(), body, c.text, DT_CENTER);
                        x += w;
                        if (&key != &keys.back())
                            p.text({x, 0, x + px(22), r.bottom}, L"+", small, c.muted, DT_CENTER);
                        x += px(22);
                    }
                    break;
                }
            }
            p.text(r, caption, body, chosen ? action : ink, DT_CENTER);
            break;
        }
        bool primary = id == IDOK || (!sheet && id == 94);
        auto face = primary ? mix(action, c.onAccent, down ? .22f : .08f * hover)
                            : mix(c.control, c.hover, down ? 1.f : hover * .8f);
        box(r, px(7), face, primary ? face : c.border);
        if (down)
            OffsetRect(&r, 0, 1);
        p.text(r, caption, body, primary ? c.onAccent : ink, DT_CENTER);
        break;
    }
    }
    if (focus && it.kind != Slider && it.kind != List &&
        !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        GetClientRect(h, &rect);
        InflateRect(&rect, -px(3), -px(3));
        DrawFocusRect(dc, &rect);
    }
}
void Panel::paint(HWND h, Item* item, HDC target) {
    PAINTSTRUCT ps{};
    HDC dest = target ? target : BeginPaint(h, &ps);
    RECT r{};
    if (target || item)
        GetClientRect(h, &r);
    else
        r = ps.rcPaint;
    if (item && item->clipped)
        IntersectRect(&r, &r, &item->visible);
    // UxTheme pools the largest buffer. Bound its size even at 200% DPI.
    int bottom = r.bottom;
    int rows = item ? bottom : std::max(64, 262144 / std::max<int>(1, r.right - r.left));
    while (r.top < bottom) {
        r.bottom = std::min(bottom, int(r.top) + rows);
        HDC dc{};
        BP_PAINTPARAMS params{sizeof params, BPPF_ERASE};
        auto buffer = BeginBufferedPaint(dest, &r, BPBF_TOPDOWNDIB, &params, &dc);
        if (!buffer)
            dc = dest;
        auto saved = SaveDC(dc);
        Paint p{dc, textTheme, colors, r};
        if (buffer)
            GetBufferedPaintBits(buffer, &p.bits, &p.pitch);
        if (item)
            drawItem(p, *item);
        else
            draw(p);
        RestoreDC(dc, saved);
        if (buffer) {
            if (!colors.acrylic || !textTheme)
                BufferedPaintSetAlpha(buffer, nullptr, 255);
            EndBufferedPaint(buffer, TRUE);
        }
        r.top = r.bottom;
    }
    if (!target)
        EndPaint(h, &ps);
}
void Panel::startMotion() {
    if (!lastTick) {
        lastTick = seconds();
        SetTimer(window, 77, 15, nullptr);
    }
}
void Panel::animate() {
    double now = seconds();
    float dt = float(std::clamp(now - lastTick, .001, .065));
    float step = float(1 - std::exp(-dt * 21));
    lastTick = now;
    bool more = false;
    bool instant = !motionEnabled();
    if (!sheet && scrollLimit) {
        double goal = scrollTargets[scrollSlot(page, subpage)];
        if (scrollOffset != goal) {
            scrollOffset += (goal - scrollOffset) * step;
            if (instant || std::abs(goal - scrollOffset) < .35)
                scrollOffset = goal;
            else
                more = true;
            shiftPage(pageShift);
            auto view = area(railWidth + 2, contentTop, baseWidth - railWidth - 2, contentBottom - contentTop);
            InvalidateRect(window, &view, FALSE);
        }
        float thumbGoal = thumbHover || thumbDrag ? 1.f : 0.f;
        if (thumbMotion != thumbGoal) {
            thumbMotion += (thumbGoal - thumbMotion) * step;
            if (instant || std::abs(thumbMotion - thumbGoal) < .018f)
                thumbMotion = thumbGoal;
            else
                more = true;
            auto track = scrollTrack();
            InvalidateRect(window, &track, FALSE);
        }
    }
    if (direction) {
        double t = instant ? 0 : std::max(0., 1. - (now - transitionStart) / .205);
        int offset = direction * int(std::round(px(11) * t * t * t));
        if (offset != pageShift) {
            shiftPage(offset);
            auto body = area(railWidth + 5, 6, baseWidth - railWidth - 10, 482);
            InvalidateRect(window, &body, FALSE);
        }
        int y = navGoal + int(std::round((navStart - navGoal) * t * t * (3 - 2 * t)));
        if (y != navY) {
            navY = y;
            auto rail = area(6, 100, 7, 430);
            InvalidateRect(window, &rail, FALSE);
        }
        if (!t)
            direction = 0;
        else
            more = true;
    }
    for (auto& i : items) {
        bool changed = false;
        auto approach = [&](float& value, bool goal) {
            if (value == float(goal))
                return;
            changed = true;
            value += (float(goal) - value) * step;
            if (std::abs(float(goal) - value) < .018f || instant || !IsWindowVisible(i.handle))
                value = float(goal);
            else
                more = true;
        };
        approach(i.hover, i.tracking);
        if (i.kind == Nav)
            approach(i.mark, i.id == 80 + page);
        if (i.kind == Toggle)
            approach(i.mark, IsDlgButtonChecked(window, i.id) != 0);
        if (changed) {
            if (i.kind == Field) {
                auto box = area(i.x, i.y, i.w, i.h);
                InvalidateRect(window, &box, FALSE);
            } else {
                InvalidateRect(i.handle, nullptr, FALSE);
            }
        }
    }
    if (!sheet && page == About && updateAnimating()) {
        bool indeterminate = updateProgress.phase == UpdateProgress::Checking || updateProgress.percent < 0;
        if (indeterminate) {
            if (!instant) {
                updatePulse += dt * 0.78f;
                if (updatePulse >= 1.f)
                    updatePulse -= 1.f;
                auto barRect = area(268, 230, 546, 16);
                InvalidateRect(window, &barRect, FALSE);
                more = true;
            }
        } else {
            float goal = std::clamp(updateProgress.percent / 100.f, 0.f, 1.f);
            if (updateBarValue != goal) {
                updateBarValue += (goal - updateBarValue) * step;
                if (std::abs(goal - updateBarValue) < .004f || instant)
                    updateBarValue = goal;
                else
                    more = true;
                auto barRect = area(268, 230, 546, 16);
                InvalidateRect(window, &barRect, FALSE);
            }
        }
    }
    if (!more) {
        KillTimer(window, 77);
        lastTick = 0;
    }
}
LRESULT CALLBACK Panel::controlProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto& panel = *reinterpret_cast<Panel*>(data);
    auto& it = *std::find_if(panel.items.begin(), panel.items.end(), [&](auto& i) { return i.handle == h; });
    if (m == WM_MOUSEWHEEL && (it.kind != Selector || !SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0)) &&
        panel.scrollWheel(w, l))
        return 0;
    if (m == WM_XBUTTONUP && GET_XBUTTON_WPARAM(w) == XBUTTON1 && panel.goBack())
        return 0;
    if (m == WM_SYSKEYDOWN && w == VK_LEFT && panel.goBack())
        return 0;
    if (m == WM_SETFOCUS && !panel.sheet)
        panel.revealItem(it);
    if (id == 150 && panel.recording) {
        if (m == WM_KILLFOCUS)
            panel.setShortcut(panel.binding);
        if (m == WM_GETDLGCODE)
            return DLGC_WANTALLKEYS;
        if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_KEYUP || m == WM_SYSKEYUP) &&
            hotkey::modifier(UINT(w))) {
            int mods = (GetKeyState(VK_CONTROL) < 0 ? MOD_CONTROL : 0) |
                       (GetKeyState(VK_MENU) < 0 ? MOD_ALT : 0) |
                       (GetKeyState(VK_SHIFT) < 0 ? MOD_SHIFT : 0) |
                       (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0 ? MOD_WIN : 0);
            SetWindowTextW(h, mods ? hotkey::name(mods << 8).c_str() : i18n::tr(L"请按下组合键…"));
            return 0;
        }
        if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) {
            panel.acceptBinding(int(hotkey::modifiers() << 8 | w));
            return 0;
        }
    }
    if (it.kind == Field) {
        if (m == WM_SETFOCUS || m == WM_KILLFOCUS) {
            auto result = DefSubclassProc(h, m, w, l);
            auto box = panel.area(it.x, it.y, it.w, it.h);
            InvalidateRect(panel.window, &box, FALSE);
            return result;
        }
        if (m == WM_MOUSEMOVE && !it.tracking) {
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
            it.tracking = TrackMouseEvent(&e) != FALSE;
            panel.startMotion();
        } else if (m == WM_MOUSELEAVE) {
            it.tracking = false;
            panel.startMotion();
        }
        return DefSubclassProc(h, m, w, l);
    }
    if (it.kind == List) {
        if (m == WM_PAINT && SendMessageW(h, LB_GETCOUNT, 0, 0) == 0) {
            panel.paint(h, &it);
            return 0;
        }
        if (id == 50) {
            auto hitEdit = [&](LPARAM ptParam) -> int {
                LRESULT hit = SendMessageW(h, LB_ITEMFROMPOINT, 0, ptParam);
                if (HIWORD(hit) != 0)
                    return -1;
                int row = LOWORD(hit);
                if (SendMessageW(h, LB_GETSEL, row, 0) <= 0)
                    return -1;
                RECT itemRect{};
                if (SendMessageW(h, LB_GETITEMRECT, row, LPARAM(&itemRect)) == LB_ERR)
                    return -1;
                auto edit = panel.listEditRect(itemRect);
                POINT pt{GET_X_LPARAM(ptParam), GET_Y_LPARAM(ptParam)};
                return PtInRect(&edit, pt) ? row : -1;
            };
            if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) {
                int row = hitEdit(l);
                if (row >= 0) {
                    if (m == WM_LBUTTONDOWN)
                        PostMessageW(panel.window, editRowMsg, WPARAM(row), 0);
                    return 0;
                }
            }
            if (m == WM_MOUSEMOVE) {
                if (!it.tracking) {
                    TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
                    it.tracking = TrackMouseEvent(&e) != FALSE;
                }
                int next = hitEdit(l);
                if (next != panel.hoverEditRow) {
                    auto invalidateRow = [&](int row) {
                        if (row < 0)
                            return;
                        RECT r{};
                        if (SendMessageW(h, LB_GETITEMRECT, row, LPARAM(&r)) != LB_ERR)
                            InvalidateRect(h, &r, FALSE);
                    };
                    int prev = panel.hoverEditRow;
                    panel.hoverEditRow = next;
                    invalidateRow(prev);
                    invalidateRow(next);
                }
            } else if (m == WM_MOUSELEAVE) {
                it.tracking = false;
                if (panel.hoverEditRow >= 0) {
                    RECT r{};
                    if (SendMessageW(h, LB_GETITEMRECT, panel.hoverEditRow, LPARAM(&r)) != LB_ERR)
                        InvalidateRect(h, &r, FALSE);
                    panel.hoverEditRow = -1;
                }
            }
        }
        return DefSubclassProc(h, m, w, l);
    }
    if (it.kind == Number) {
        if (m == WM_GETDLGCODE && w == VK_RETURN)
            return DLGC_WANTMESSAGE;
        if (m == WM_KEYDOWN && w == VK_RETURN) {
            SetFocus(GetDlgItem(panel.window, int(id) - 40));
            return 0;
        }
        if (m == WM_SETFOCUS) {
            auto result = DefSubclassProc(h, m, w, l);
            SendMessageW(h, EM_SETLIMITTEXT, 3, 0);
            SetDlgItemInt(panel.window, int(id),
                          UINT(SendDlgItemMessageW(panel.window, int(id) - 40, TBM_GETPOS, 0, 0)), FALSE);
            PostMessageW(h, EM_SETSEL, 0, -1);
            return result;
        }
        if (GetFocus() == h && (m == WM_PAINT || m == WM_ERASEBKGND || m == WM_PRINTCLIENT))
            return DefSubclassProc(h, m, w, l);
    }
    switch (m) {
    case WM_PAINT:
        panel.paint(h, &it);
        return 0;
    case WM_PRINTCLIENT:
        panel.paint(h, &it, HDC(w));
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (it.kind == Slider) {
            SetFocus(h);
            SliderTrack track(h, panel.px(16));
            if (m == WM_LBUTTONDBLCLK) {
                SendMessageW(h, TBM_SETPOS, TRUE, id == 28 ? track.hi : SendMessageW(h, TBM_GETTIC, 0, 0));
                SendMessageW(panel.window, WM_HSCROLL, TB_THUMBPOSITION, LPARAM(h));
                return 0;
            }
            int delta = GET_X_LPARAM(l) - track.x(track.value);
            RECT bounds{};
            GetClientRect(h, &bounds);
            int dy = GET_Y_LPARAM(l) - (id == 17 ? panel.px(16) : bounds.bottom / 2);
            panel.grabOffset = std::hypot(delta, dy) <= panel.px(11) ? delta : 0;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            if (panel.grabOffset == 0)
                track.drag(h, GET_X_LPARAM(l), false);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (it.kind == Slider && GetCapture() == h) {
            SliderTrack(h, panel.px(16)).drag(h, GET_X_LPARAM(l) - panel.grabOffset, true);
            ReleaseCapture();
            return 0;
        }
        break;
    case WM_CANCELMODE:
        if (it.kind == Slider && GetCapture() == h)
            ReleaseCapture();
        break;
    case WM_CAPTURECHANGED:
        InvalidateRect(h, nullptr, FALSE);
        break;
    case WM_MOUSEMOVE:
        if (it.kind == Slider && GetCapture() == h) {
            SliderTrack(h, panel.px(16)).drag(h, GET_X_LPARAM(l) - panel.grabOffset, false);
            return 0;
        }
        if (!it.tracking && it.kind != Label && it.kind != Number) {
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
            it.tracking = TrackMouseEvent(&e) != FALSE;
            if (id == 17)
                SendMessageW(panel.window, WM_HSCROLL, TB_THUMBTRACK, LPARAM(h));
            panel.startMotion();
        }
        break;
    case WM_MOUSELEAVE:
        it.tracking = false;
        panel.startMotion();
        break;
    case BM_SETCHECK:
        if (it.kind == Toggle) {
            if (!IsWindowVisible(h))
                it.mark = w == BST_CHECKED;
            else
                panel.startMotion();
        }
        break;
    case WM_ENABLE:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_SETTEXT:
    case WM_UPDATEUISTATE:
    case CB_SETCURSEL:
    case TBM_SETPOS:
    case BM_SETSTATE:
    case BM_SETSTYLE: {
        auto result = DefSubclassProc(h, m, w, l);
        InvalidateRect(h, nullptr, FALSE);
        return result;
    }
    }
    return DefSubclassProc(h, m, w, l);
}
} // namespace settings
