#pragma once
#include "core/config.h"
#include "windowing/surface.h"
#include "update.h"
#include <commctrl.h>
#include <unordered_map>

namespace settings {
using surface::initialAppearance;
using surface::Paint;
using surface::Palette;
class Panel {
  public:
    enum Page { General, Layout, Appearance, Apps, About, Lab, Interaction, Backup, All };
    enum Subpage { Root = 0, SubEdge = 1, SubFolders = 2, SubHover = 3, SubShortcuts = 4, SubCount = 5 };

  private:
    enum Kind { Nav, Action, Toggle, Selector, Slider, Label, Number, Field, List, Entry };
    struct Item {
        int page, id;
        Kind kind;
        int x, y, w, h;
        const wchar_t* text;
        int subpage = Root;
        HWND handle{};
        float hover{}, mark{};
        bool tracking{};
        bool clipped{};
        RECT visible{};
    };
    HWND window{};
    Page page = General;
    int subpage = Root;
    int style{}, dpi{}, grabOffset{}, pageShift{};
    int baseWidth = 860, baseHeight = 552;
    static constexpr int railWidth = 224, contentLeft = 256, contentWidth = 570;
    static constexpr int contentTop = 70, contentBottom = 472;
    double scrollOffset{}, scrollTargets[int(All) + int(SubCount)]{};
    int scrollLimit{}, thumbGrab{};
    bool thumbHover{}, thumbDrag{};
    RECT backRect{}, parentCrumbRect{};
    bool backHover{}, parentCrumbHover{};
    std::unordered_map<int, wstring> entrySummaries;
    float thumbMotion{};
    double transitionStart{};
    int direction{}, navY{100}, navStart{100}, navGoal{100};
    double scale{}, lastTick{};
    Palette colors{};
    wstring status;
    bool reduceMotion{}, transparent{}, sheet{}, dirty{}, warningSheet{}, advanced{};
    int sheetId{};
    wstring sheetTitle, sheetSubtitle, sheetBody, emptyText;
    wstring previewTitle, previewDetail, errorText;
    int errorField{}, hoverEditRow{-1};
    HICON previewIcon{};
    HFONT body{}, small{}, strong{}, heading{}, symbols{};
    HICON logo{};
    HANDLE textTheme{};
    std::shared_ptr<UpdateCheck> update;
    std::shared_ptr<UpdateInstall> install;
    UpdateProgress updateProgress;
    float updateBarValue{}, updatePulse{};
    static constexpr UINT updatePollTimer = 79;
    vector<Item> items;
    int px(int n) const { return int(std::round(scale * n)); }
    RECT area(int x, int y, int w, int h) const { return {px(x), px(y), px(x + w), px(y + h)}; }
    void layout();
    void freeFonts();
    void freePreview();
    int scrollSlot(Page p, int sub) const { return sub ? All + sub - 1 : int(p); }
    bool itemActive(const Item& it) const { return it.page == page && it.subpage == subpage; }
    void switchPage(Page next, int nextSub = Root);
    bool motionEnabled() const;
    bool updateAnimating() const;
    void startMotion();
    void animate();
    void shiftPage(int offset);
    int pageOffset() const { return pageShift - px(int(std::round(scrollOffset))); }
    RECT viewport() const { return area(railWidth + 2, contentTop, baseWidth - railWidth - 28, contentBottom - contentTop); }
    RECT scrollTrack() const { return area(baseWidth - 26, contentTop + 4, 22, contentBottom - contentTop - 8); }
    RECT scrollThumb() const;
    void scrollTo(double offset, bool immediate = false);
    bool scrollWheel(WPARAM w, LPARAM l);
    void revealItem(const Item& item);
    void draw(Paint& p);
    void drawPage(Paint& p);
    void drawScrollbar(Paint& p);
    void drawUpdateCard(Paint& p);
    void drawItem(Paint& p, Item& item);
    bool showsSheetItem(int id) const { return sheetId != 102 || id < 172 || id > 179 || advanced; }
    void paint(HWND h, Item* item, HDC target = nullptr);
    void change(int id);
    void checkResult();
    void pollUpdate();
    void invalidateUpdateCard();
    bool recording = false;
    int binding = 0;
    void bindingHint(const wchar_t* hint);
    void acceptBinding(int value);
    static LRESULT CALLBACK controlProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

  public:
    static constexpr UINT editRowMsg = WM_APP + 67;
    ~Panel();
    bool listening() const { return recording; }
    int shortcut() const { return binding; }
    void setShortcut(int value);
    static constexpr UINT captureKey = WM_APP + 86;
    void create(HWND h, int choice);
    void createSheet(HWND h, int choice, int dialogId, bool editing, bool deferredSave);
    void createConfirm(HWND h, int choice, const wstring& title, const wstring& message,
                       const wstring& okLabel, const wstring& cancelLabel, bool warning, bool defaultCancel);
    bool handle(UINT message, WPARAM w, LPARAM l);
    const Palette& theme() const { return colors; }
    int appearance() const { return style; }
    Page currentPage() const { return page; }
    int currentSubpage() const { return subpage; }
    bool inSubpage() const { return subpage != Root; }
    bool goBack();
    void setEntrySummary(int id, const wstring& text);
    static const wchar_t* subpageTitle(int subpage);
    static const wchar_t* resetLabel(Page page, int subpage = Root);
    int listRowHeight() const { return px(52); }
    int hoveredEditRow() const { return hoverEditRow; }
    RECT listEditRect(RECT itemRect) const;
    void drawListRow(DRAWITEMSTRUCT& d, HICON icon, const wstring& title, const wstring& subtitle,
                     const wstring& badge, bool checked, bool hasCheckbox, bool hasEdit) const;
    bool changingPage(int id) const {
        return !sheet && ((id >= 80 && id < 80 + All && (id != 80 + page || subpage != Root)) ||
                          (id >= 220 && id <= 223));
    }
    void applyStyle(int next);
    void retranslate();
    void setPins(size_t count);
    void setDirty(bool value);
    void setPreview(HICON icon, const wstring& title, const wstring& detail);
    void showAdvanced(bool expanded);
    void setError(int fieldId, const wstring& message);
    void setEmptyText(const wstring& text);
    void note(const wstring& text);
};
bool confirm(HWND owner, int style, const wstring& title, const wstring& message,
             const wstring& okLabel = i18n::tr(L"确定"), const wstring& cancelLabel = i18n::tr(L"取消"),
             bool warning = false, bool defaultCancel = true);
} // namespace settings
