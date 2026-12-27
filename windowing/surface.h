#pragma once
#include "core/base.h"
#include <uxtheme.h>
namespace surface {
struct Palette {
    COLORREF rail, canvas, paper, control, border, text, muted, accent, onAccent, highlight, hover;
    bool dark, acrylic;
};
Palette palette(int choice, bool glass);
int initialAppearance(int saved);
HFONT symbols(int size);
bool setBackdrop(HWND h, int choice);

COLORREF mix(COLORREF a, COLORREF b, float t);
struct Paint {
    HDC dc;
    HTHEME theme;
    const Palette& colors;
    RECT clip;
    RGBQUAD* bits{};
    int pitch{};

    void fill(RECT r, COLORREF color, int radius = 0, int opacity = -1);
    void text(RECT r, LPCWSTR s, HFONT font, COLORREF color, int align = DT_LEFT);
};
} // namespace surface
