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
    enum Page { General, Layout, Appearance, Apps, About, All };
    enum Kind { Nav, Action, Toggle, Choice, Selector, Slider, Label, Number };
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
    int style{}, dpi{};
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
    void applyStyle(int next);
    void animate();
    void draw(Paint& p);
    void drawItem(Paint& p, Item& item);
    void paint(HWND h, Item* item, HDC target = nullptr);
    void change(int id);
    void checkResult();
    static LRESULT CALLBACK controlProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

  public:
    ~Panel();
    void create(HWND h, int choice);
    void decorate(HWND h, int choice);
    bool handle(UINT message, WPARAM w, LPARAM l);
    const Palette& theme() const { return colors; }
    int appearance() const { return style; }
    void setPins(size_t count);
    void note(const wstring& text);
};
} // namespace settings
