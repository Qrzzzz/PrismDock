#include "surface.h"
namespace surface {
HFONT symbols(int size) {
    // Register the embedded subset once for the lifetime of this process.
    static const auto resource = [] {
        auto data = FindResourceW(nullptr, MAKEINTRESOURCEW(201), RT_RCDATA);
        DWORD count{};
        return data ? AddFontMemResourceEx(LockResource(LoadResource(nullptr, data)),
                                           SizeofResource(nullptr, data), nullptr, &count)
                    : nullptr;
    }();
    return CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, resource ? L"PrismLucide" : L"Segoe UI");
}
static bool highContrast() {
    HIGHCONTRASTW hc{sizeof hc};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}
int initialAppearance(int saved) {
    if (saved >= 0 && saved < 4)
        return saved;
    DWORD light = 1, bytes = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
    return (saved & 2) | (light ? 0 : 1);
}
bool setBackdrop(HWND h, int choice) {
    BOOL dark = (choice & 1) != 0;
    DWORD enabled = 1, bytes = sizeof enabled;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &enabled, &bytes);
    bool wanted = (choice & 2) && enabled && !highContrast();
    DwmSetWindowAttribute(h, 20, &dark, sizeof dark);
    // DWMSBT_TRANSIENTWINDOW is Desktop Acrylic on Windows 11 22H2+.
    int type = wanted ? 3 : 1;
    auto result = DwmSetWindowAttribute(h, 38, &type, sizeof type);
    MARGINS margins{};
    if (wanted && SUCCEEDED(result))
        margins = {-1, -1, -1, -1};
    return SUCCEEDED(DwmExtendFrameIntoClientArea(h, &margins)) && margins.cxLeftWidth == -1;
}
Palette palette(int choice, bool glass) {
    if (highContrast()) {
        auto bg = GetSysColor(COLOR_WINDOW), fg = GetSysColor(COLOR_WINDOWTEXT);
        return {
            bg, bg, bg,    bg,   fg, fg, fg, GetSysColor(COLOR_HIGHLIGHT), GetSysColor(COLOR_HIGHLIGHTTEXT),
            bg, bg, false, false};
    }
    if (choice & 1)
        return {RGB(25, 29, 38),
                RGB(31, 36, 46),
                RGB(42, 49, 63),
                RGB(55, 64, 80),
                RGB(75, 87, 107),
                RGB(245, 248, 255),
                RGB(191, 201, 217),
                RGB(146, 201, 255),
                RGB(13, 39, 67),
                RGB(51, 79, 116),
                RGB(65, 78, 98),
                true,
                glass};
    return {RGB(231, 237, 245),
            RGB(241, 245, 250),
            RGB(251, 252, 254),
            RGB(255, 255, 255),
            RGB(211, 220, 232),
            RGB(29, 37, 52),
            RGB(85, 98, 117),
            RGB(20, 99, 191),
            RGB(255, 255, 255),
            RGB(215, 232, 252),
            RGB(231, 236, 244),
            false,
            glass};
}
COLORREF mix(COLORREF a, COLORREF b, float t) {
    auto m = [&](int x, int y) { return int(x * (1 - t) + y * t + .5f); };
    return RGB(m(GetRValue(a), GetRValue(b)), m(GetGValue(a), GetGValue(b)), m(GetBValue(a), GetBValue(b)));
}
// GDI does not preserve alpha on rounded shapes. Write the small DIB spans in
// premultiplied BGRA, then let UxTheme compose antialiased text on the same surface.
void Paint::fill(RECT r, COLORREF color, int radius, int opacity) {
    if (!bits) {
        SelectObject(dc, GetStockObject(NULL_PEN));
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, color);
        RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, 2 * radius, 2 * radius);
        return;
    }
    RECT part{};
    if (!IntersectRect(&part, &r, &clip))
        return;
    int a = 255;
    if (colors.acrylic) {
        if (color == colors.rail)
            a = colors.dark ? 38 : 119;
        else if (color == colors.canvas)
            a = colors.dark ? 96 : 153;
        else if (color == colors.paper)
            a = colors.dark ? 159 : 193;
    }
    if (opacity >= 0)
        a = opacity;
    RGBQUAD p{BYTE(GetBValue(color) * a / 255), BYTE(GetGValue(color) * a / 255),
              BYTE(GetRValue(color) * a / 255), BYTE(a)};
    radius = std::min<int>({radius, int(r.right - r.left) / 2, int(r.bottom - r.top) / 2});
    for (int y = part.top; y < part.bottom; ++y) {
        int edge = std::min(int(y - r.top), int(r.bottom - y - 1));
        float inset = 0;
        if (edge < radius) {
            float dy = radius - edge - .5f;
            inset = radius - std::sqrt(radius * radius - dy * dy);
        }
        int left = r.left + int(inset), right = r.right - int(inset);
        auto row = bits + (y - clip.top) * pitch;
        auto pixel = [&](int x) {
            if (x < part.left || x >= part.right)
                return;
            auto& q = row[x - clip.left];
            auto blend = [t = inset - int(inset)](BYTE a, BYTE b) { return BYTE(a + (b - a) * t + .5f); };
            q = {blend(p.rgbBlue, q.rgbBlue), blend(p.rgbGreen, q.rgbGreen), blend(p.rgbRed, q.rgbRed),
                 blend(p.rgbReserved, q.rgbReserved)};
        };
        if (inset > 0) {
            pixel(left++);
            pixel(--right);
        }
        left = std::max<int>(left, part.left);
        right = std::min<int>(right, part.right);
        if (left < right)
            std::fill_n(row + (left - clip.left), right - left, p);
    }
}
void Paint::text(RECT r, LPCWSTR s, HFONT font, COLORREF color, int align) {
    RECT bounds;
    if (!*s || !IntersectRect(&bounds, &clip, &r))
        return;
    SelectObject(dc, font);
    DWORD flags = DT_END_ELLIPSIS | DT_NOPREFIX | align;
    if (!(align & DT_WORDBREAK))
        flags |= DT_SINGLELINE | DT_VCENTER;
    if (theme && bits) {
        DTTOPTS opts{sizeof opts, DTT_TEXTCOLOR | DTT_COMPOSITED, color};
        if (SUCCEEDED(DrawThemeTextEx(theme, dc, 0, 0, s, -1, flags, &r, &opts)))
            return;
    }
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, flags);
}
} // namespace surface
