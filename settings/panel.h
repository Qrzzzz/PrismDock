#pragma once
#include "core/config.h"
#include "windowing/surface.h"
#include "update.h"
#include <commctrl.h>

namespace settings {
using surface::initialAppearance;
using surface::Paint;
using surface::Palette;
class Panel {
    enum Page { General, Layout, Appearance, Apps, About, Lab, Interaction, Keys, All };
    enum Kind { Nav, Action, Toggle, Selector, Slider, Label, Number };
    struct Item {
        int page, id;
        Kind kind;
        int x, y, w, h;
        const wchar_t* text;
        HWND handle{};
        float hover{}, mark{};
        bool tracking{};
    };
    HWND window{};
    Page page = General;
    int style{}, dpi{}, grabOffset{}, pageShift{};
    double transitionStart{};
    int direction{}, navY{100}, navStart{100}, navGoal{100};
    double scale{}, lastTick{};
    Palette colors{};
    wstring status;
    bool reduceMotion{}, transparent{}, auxiliary{};
    HFONT body{}, small{}, strong{}, heading{}, symbols{};
    HICON logo{};
    HANDLE textTheme{};
    std::shared_ptr<UpdateCheck> update;
    vector<Item> items;
    int px(int n) const { return int(std::round(scale * n)); }
    RECT area(int x, int y, int w, int h) const { return {px(x), px(y), px(x + w), px(y + h)}; }
    void layout();
    void freeFonts();
    void switchPage(Page next);
    bool motionEnabled() const;
    void startMotion();
    void animate();
    void shiftPage(int offset);
    void draw(Paint& p);
    void drawItem(Paint& p, Item& item);
    void paint(HWND h, Item* item, HDC target = nullptr);
    void change(int id);
    void checkResult();
    bool recording = false;
    int binding = 0;
    void bindingHint(const wchar_t* hint);
    void acceptBinding(int value);
    static LRESULT CALLBACK controlProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

  public:
    ~Panel();
    bool listening() const { return recording; }
    int shortcut() const { return binding; }
    void setShortcut(int value);
    static constexpr UINT captureKey = WM_APP + 86;
    void create(HWND h, int choice);
    void decorate(HWND h, int choice);
    bool handle(UINT message, WPARAM w, LPARAM l);
    const Palette& theme() const { return colors; }
    int appearance() const { return style; }
    bool changingPage(int id) const { return id >= 80 && id <= 87 && id != 80 + page; }
    void applyStyle(int next);
    void setPins(size_t count);
    void note(const wstring& text);
};
} // namespace settings
