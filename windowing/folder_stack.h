#pragma once
#include "shell/integration.h"
#include <uxtheme.h>

class FolderStack {
    struct Entry {
        wstring name;
        integration::Icon icon;
    };
    struct Job;
    struct Cell {
        RECT picture{}, caption{};
    };
    static constexpr int maxEntries = 7;
    static constexpr UINT_PTR frameTimer = 1;
    static constexpr UINT ready = WM_APP + 1;
    HWND window{}, source{}, hub{}, tooltip{};
    HDC dc{};
    HBITMAP bitmap{};
    RGBQUAD* bits{};
    HFONT font{};
    HTHEME theme{};
    RECT work{}, anchor{}, frame{};
    Cell explorer;
    vector<Cell> cells;
    vector<Entry> entries;
    std::shared_ptr<Job> job;
    fs::path folder;
    std::function<void(const fs::path&)> openPath;
    int tile = -1, side{}, limit{}, hot = -1, pressed = -1;
    float dpi = 1.f, opacity{};
    double lastFrame{};
    bool motion{}, retiring{}, loading{}, unreadable{}, tracking{};

    int px(float value) const { return int(std::round(dpi * value)); }
    int inward() const { return side == 0 || side == 3 ? -1 : 1; }
    bool vertical() const { return side >= 2; }
    bool arrange();
    void render();
    void present();
    void animate();
    void refreshItems(UINT_PTR generation);
    void setTooltip();
    void notifyDock() const;
    int hit(POINT p) const;
    void activate(int index);
    static void enumerate(std::shared_ptr<Job> job, fs::path folder, int limit, HWND target);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);

  public:
    static constexpr UINT changed = WM_APP + 68;
    ~FolderStack();
    bool open(HWND dock, HWND controller, int index, fs::path path, RECT workArea, RECT iconAnchor,
              int dockSide, float scale, bool animate, std::function<void(const fs::path&)> launch);
    bool shown() const { return window && !retiring; }
    HWND handle() const { return shown() ? window : nullptr; }
    bool sourceIs(HWND dock) const { return shown() && source == dock; }
    bool openedAt(HWND dock, int index) const { return sourceIs(dock) && tile == index; }
    void outsideClick(POINT p);
    void dismiss();
    void close();
    static integration::Icon collapseIcon(int side);
};
