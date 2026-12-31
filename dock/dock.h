#pragma once
#include "label.h"
#include "status.h"
#include <future>
#include "animation/genie.h"
#include "recent.h"
#include "windowing/watch.h"
#include "windowing/preview.h"
#include "windowing/folder_stack.h"
#include "shell/integration.h"
struct Model {
    Config config;
    std::optional<DockVisual> settingsVisual;
    const DockVisual& visual() const { return settingsVisual ? *settingsVisual : config; }
    Config layoutConfig() const {
        auto result = config;
        static_cast<DockVisual&>(result) = visual();
        return result;
    }
    vector<Pin> items;
    Recent recent;
    bool shareView = false, snipping = false;
    double wheelUntil = 0;
    vector<integration::Icon> icons;
    struct Running {
        int count = 0, front = -1, unread = 0, progress = -1;
        bool operator==(const Running&) const = default;
    };
    vector<Running> running;
    vector<integration::Window> lastTasks;
    Preview preview;
    FolderStack folderStack;
    HWND hub{}, lastQQ{}, lastWeixin{}, keyboard{};
    UINT repeatDelay = 0;
    bool modal = false, dark = false, systemMotion = true;
    bool animate() const { return config.motion && systemMotion; }
    std::function<void(wstring)> requestDrag;
    std::function<void(int, POINT, bool)> menu;
    std::function<void(int, int)> move;
    std::function<void(vector<wstring>, bool, int)> drop;
    void launch(HWND owner, Pin pin) {
        if (!integration::launch(owner, pin) || !config.recent || config.excludes(pin.path))
            return;
        fs::path path(pin.path);
        auto ext = path.extension();
        if (path.is_absolute() && _wcsicmp(ext.c_str(), L".exe") && _wcsicmp(ext.c_str(), L".lnk"))
            recent.remember(std::move(pin), true);
    }
    bool needIds() const {
        return std::any_of(icons.begin(), icons.end(), [](auto& a) { return a && !a->id.empty(); });
    }
    integration::Icon iconFor(size_t i) const {
        return i < icons.size() && icons[i] && icons[i]->path == items[i].path ? icons[i] : nullptr;
    }
    // Use the same order and filtering for the indicator and hover thumbnails.
    void eachWindow(size_t i, const auto& visit) const {
        auto icon = iconFor(i);
        for (auto& w : lastTasks)
            if (!w.tray && integration::matches(w, items[i], icon) && IsWindowVisible(w.h))
                visit(w);
    }
    void scan() {
        HWND front = GetForegroundWindow();
        running.assign(items.size(), {});
        for (size_t i = 0; i < items.size(); i++)
            eachWindow(i, [&](auto& w) {
                if (w.h == front)
                    running[i].front = running[i].count;
                ++running[i].count;
                if (config.badges || config.progress) {
                    wchar_t title[384]{};
                    auto length = GetWindowTextW(w.h, title, 384);
                    if (config.badges)
                        running[i].unread = std::max(running[i].unread, status::unread(title));
                    if (config.progress) {
                        CharLowerBuffW(title, length);
                        int progress = status::progress(title);
                        if (progress >= 0 && (running[i].progress < 0 || w.h == front))
                            running[i].progress = progress;
                    }
                }
            });
    }
    // Resolve the clicked target again. Explorer may have navigated in the same HWND.
    vector<integration::Window> targets(size_t i) const {
        auto pin = items[i];
        if (!pin.arguments.empty() || integration::isWeb(pin.path))
            return {};
        auto icon = iconFor(i);
        fs::path target(icon ? icon->target : pin.path);
        bool folders = _wcsicmp(target.extension().c_str(), L".exe") ||
                       !_wcsicmp(target.filename().c_str(), L"explorer.exe");
        auto tasks = integration::windows(icon && !icon->id.empty(), folders);
        vector<integration::Window> result;
        const integration::Window* hidden = nullptr;
        for (auto& w : tasks) {
            if (!integration::matches(w, pin, icon))
                continue;
            if (!w.tray)
                result.push_back(std::move(w));
            else if (!hidden || w.h == lastQQ || w.h == lastWeixin)
                hidden = &w;
        }
        if (result.empty() && hidden)
            result.push_back(*hidden);
        return result;
    }
};
struct Tile {
    wstring path, arguments;
    Motion center, zoom, entry, lift, keycap;
    float dragCross = 0;
    double bounce = -1;
    integration::Icon icon;
};
class Dock {
    Model& model;
    Config& c;
    HWND h{};
    Layout l;
    std::future<std::unique_ptr<Glass>> prepared;
    std::unique_ptr<Glass> glass;
    vector<Tile> tiles;
    vector<Sprite> sprites;
    Motion reveal, extent, separator, labelPop;
    float dividerPos = 0;
    bool wanted = false, desktop = false, inside = false, edge = false, tracking = false, drag = false,
         refresh = false;
    POINT pointer{-1000, -1000}, down{}, keyboardCursor{};
    int held = -1, middleHeld = -1, over = -1, removing = -1;
    double previous = 0, next = 0, edgeUntil = 0, edgeStart = 0;
    RECT hit{}, lastRegion{};
    bool external = false, trashHover = false;
    int insertion = -1;
    int wheelTile = -1, wheelDelta = 0, dragTarget = -1;
    HWND wheelWindow{}, dragWindow{};
    double targetSince = 0;
    bool switched = false, choosingDrop = false;
    void wheel(POINT, int);
    void switchDrop();
    void trackDrop();
    Motion opening;
    HWND label{};
    LabelSurface floating;
    Genie genie;
    int slide = 0;
    int regionRadius = -1;
    int labelAxis = 0, labelDigit = 0, numbersOrigin = 0;
    double numbersSince = -1;
    wstring labelText;
    integration::Icon dragIcon;
    wstring dragPath;
    int lastInsert = -1;
    void showLabel();
    RECT itemAnchor(int i) const;
    void previewWindows(int i, const vector<integration::Window>& handles, bool passive);
    int slot(POINT) const;
    int dragDestination(int from, POINT p) const {
        RECT keep = l.rest;
        OffsetRect(&keep, -l.area.left, -l.area.top);
        InflateRect(&keep, int(28 * l.dpi), int(28 * l.dpi));
        if (!PtInRect(&keep, p))
            return -1;
        if (from < int(c.pins.size()))
            return std::min(l.index(p, int(tiles.size())), l.more >= 0 ? l.more - 1 : int(c.pins.size()) - 1);
        float axis = l.vertical ? p.y : p.x;
        float divider = l.span * .5f + (c.pins.size() - tiles.size() * .5f) * l.step;
        // Keep the new last slot available until the pointer crosses the moving separator.
        if (axis > std::max(divider, separator.value))
            return -1;
        float index = (axis - l.span * .5f + l.divider * .5f) / l.step + tiles.size() * .5f;
        return std::clamp(int(floorf(index)), 0, int(c.pins.size()));
    }
    enum class Material { Cold, Real, Flat, Software } material = Material::Cold;
    bool keepWarm() const { return c.mode == Mode::Intelligent && c.edge; }
    void initRenderer();
    void background();
    void paint();
    void hover(POINT);
    enum class Invoke { Keyboard, Click, NewWindow };
    void invoke(int, Invoke);
    void input(UINT, LPARAM);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);

  public:
    Dock(Model&, HMONITOR);
    ~Dock();
    void navigate(UINT key);
    void evaluate();
    void updateVisual(bool geometry, bool captureRange);
    void sharingChanged();
    void freezeForSnip();
    void dragPreview(const integration::Icon& icon) {
        if (external && icon && icon->path == dragPath) {
            dragIcon = icon;
            schedule();
        }
    }
    void checkEdge(POINT);
    void schedule() { refresh = true; }
    void tick(double);
    double deadline() const { return refresh ? next : 1e30; }
    bool interacting() const {
        return held >= 0 || middleHeld >= 0 || external || inside || model.keyboard == h;
    }
    bool displayed() const { return wanted; }
    bool edgeActive() const { return edge; }
    const Layout& layout() const { return l; }
    void reorder();
    void unpin(int i);
    HWND handle() const { return h; }
};
