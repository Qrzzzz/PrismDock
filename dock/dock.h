#pragma once
#include "layout.h"
#include "windowing/watch.h"
#include "windowing/preview.h"
#include "shell/integration.h"
struct Model {
    Config config;
    vector<integration::Icon> icons;
    vector<vector<HWND>> running;
    Preview preview;
    HWND hub{};
    bool modal = false, dark = false;
    std::function<void(int, POINT)> menu;
    std::function<void(int, int)> move;
    std::function<void(vector<wstring>, bool)> drop;
    void scan() {
        running.assign(config.pins.size(), {});
        bool ids=std::any_of(icons.begin(),icons.end(),[](auto& a){return a&&!a->id.empty();});
        for (auto& w : integration::windows(ids))
            for (size_t i = 0; i < config.pins.size(); i++)
                if (integration::matches(w, config.pins[i], i < icons.size() ? icons[i] : nullptr))
                    running[i].push_back(w.h);
    }
};
struct Tile {
    wstring path;
    Motion center, zoom, entry;
    double bounce = -1;
    integration::Icon icon;
};
class Dock {
    Model& model;
    Config& c;
    HWND h{};
    Layout l;
    std::unique_ptr<Glass> glass;
    vector<Tile> tiles;
    vector<Sprite> sprites;
    Motion reveal;
    bool wanted = false, desktop = false, inside = false, edge = false, tracking = false, drag = false,
         refresh = false;
    POINT pointer{-1000, -1000}, down{};
    int held = -1, over = -1, removing = -1;
    double previous = 0, next = 0, edgeUntil = 0;
    RECT hit{}, lastRegion{};
    enum class Material { Cold, Real, Flat, Software } material = Material::Cold;
    void initRenderer();
    void background();
    void paint();
    void hover(POINT);
    void invoke(int);
    void input(UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);

  public:
    Dock(Model&, HMONITOR);
    ~Dock();
    void evaluate();
    void checkEdge(POINT);
    void schedule() {
        refresh = true;
        next = 0;
    }
    void invalidate() {
        if (glass)
            glass->invalidate();
        schedule();
    }
    void tick(double);
    double deadline() const { return refresh ? next : 1e30; }
    bool displayed() const { return wanted; }
    bool edgeActive() const { return edge; }
    wstring status() const;
    const Layout& layout() const { return l; }
    void reorder();
    void unpin(int i);
    HWND handle() const { return h; }
};
