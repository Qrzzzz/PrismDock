#pragma once
#include "label.h"
#include "recent.h"
#include "windowing/watch.h"
#include "windowing/preview.h"
#include "shell/integration.h"
struct Model {
    Config config;
    vector<Pin> items;
    Recent recent;
    bool shareView = false;
    vector<integration::Icon> icons;
    vector<vector<HWND>> running;
    Preview preview;
    HWND hub{}, lastQQ{}, lastWeixin{};
    bool modal = false, dark = false;
    std::function<void(wstring)> requestDrag;
    std::function<void(int, POINT)> menu;
    std::function<void(int, int)> move;
    std::function<void(vector<wstring>, bool, int)> drop;
    vector<integration::Window> tasks() const {
        bool ids = std::any_of(icons.begin(), icons.end(), [](auto& a) { return a && !a->id.empty(); });
        return integration::windows(ids);
    }
    void scan() { scan(tasks()); }
    void scan(const vector<integration::Window>& windows) {
        running.assign(items.size(), {});
        for (size_t i = 0; i < items.size(); i++) {
            HWND hidden = nullptr;
            for (auto& w : windows) {
                auto icon =
                    i < icons.size() && icons[i] && icons[i]->path == items[i].path ? icons[i] : nullptr;
                if (!integration::matches(w, items[i], icon) && w.h != items[i].window)
                    continue;
                if (!w.tray)
                    running[i].push_back(w.h);
                else if (!hidden || w.h == lastQQ || w.h == lastWeixin)
                    hidden = w.h;
            }
            if (running[i].empty() && hidden)
                running[i].push_back(hidden);
        }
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
    bool external = false, trashHover = false;
    int insertion = -1;
    Motion opening;
    HWND label{};
    LabelSurface floating;
    int slide = 0;
    int labelAxis = 0;
    wstring labelText;
    integration::Icon dragIcon;
    wstring dragPath;
    int lastInsert = -1;
    void showLabel();
    int slot(POINT) const;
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
    void sharingChanged();
    void dragPreview(const integration::Icon& icon) {
        if (external && icon && icon->path == dragPath) {
            dragIcon = icon;
            schedule();
        }
    }
    void checkEdge(POINT);
    void schedule() { refresh = true; }
    void invalidate() {
        if (glass)
            glass->invalidate();
        schedule();
    }
    void tick(double);
    double deadline() const { return refresh ? next : 1e30; }
    bool interacting() const { return held >= 0 || external || inside; }
    bool displayed() const { return wanted; }
    bool edgeActive() const { return edge; }
    wstring status() const;
    const Layout& layout() const { return l; }
    void reorder();
    void unpin(int i);
    HWND handle() const { return h; }
};
