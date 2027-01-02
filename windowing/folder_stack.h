#pragma once
#include "animation/motion.h"
#include "shell/integration.h"

class FolderStack {
  public:
    struct Options {
        FolderAction action = FolderAction::Bottom;
        FolderSort sort = FolderSort::Modified;
        int limit = 7;
        bool grid = false;
        int gridCols = 3;
        bool gridTopDown = true;
    };

  private:
    struct SpriteBitmap {
        int width{}, height{};
        vector<RGBQUAD> pixels;
        vector<uint8_t> shadow;
        int shadowPad{};
        bool card{};
    };
    struct CachedSprite {
        int width{}, height{};
        float centerX{}, centerY{};
        vector<RGBQUAD> normal;
        vector<RGBQUAD> hovered;
    };
    struct TextMask {
        int width{}, height{};
        vector<uint8_t> alpha;
        wstring display;
        bool truncated{};
    };
    struct Entry {
        wstring name;
        integration::Icon icon;
        bool thumbnail{};
        bool directory{};
    };
    struct Job;
    struct Cell {
        float picX{}, picY{}, picW{}, picH{};
        float capX{}, capY{}, capW{}, capH{};
        float angle{};
        Motion progress;
        Motion hover;
        double delay{};
        TextMask caption;
        SpriteBitmap artwork;
        CachedSprite capSprite;
        CachedSprite picSprite;
        const integration::Asset* decodedIcon{};
        bool decodedThumbnail{};
        bool decodedDirectory{};
        int gridC{}, gridR{}, drawLayer{};
    };
    static constexpr int maxEntries = 12;
    static constexpr int maxGridEntries = 60;
    static constexpr UINT_PTR frameTimer = 1;
    static constexpr UINT_PTR revealTimer = 2;
    static constexpr UINT ready = WM_APP + 1;
    HWND window{}, source{}, hub{}, tooltip{};
    HDC dc{};
    HBITMAP bitmap{};
    RGBQUAD* bits{};
    HFONT font{}, font2x{};
    RECT work{}, anchor{}, frame{};
    POINT lastMouse{-100000, -100000};
    float anchorX{}, anchorY{};
    Cell explorer;
    wstring explorerFullCaption;
    vector<Cell> cells;
    vector<Entry> entries;
    std::shared_ptr<Job> job;
    fs::path folder;
    Options opts{};
    std::function<void(const fs::path&)> openPath;
    int tile = -1, side{}, limit{}, totalCount{}, hot = -1, pressed = -1;
    int gridCols = 1, gridRows = 1;
    int artworkMaxPx = 68;
    float dpi = 1.f;
    double lastFrame{}, animStart{}, retireStart{};
    bool darkMode{}, motion{}, revealed{}, retiring{}, loading{}, unreadable{}, tracking{};
    bool hasAction{}, gridActive{};

    int px(float value) const { return int(std::round(dpi * value)); }
    int inward() const { return side == 0 || side == 3 ? -1 : 1; }
    bool vertical() const { return side >= 2; }
    bool arrange();
    void syncArtwork();
    void bakeCapsule(Cell& cell) const;
    void bakeActionCapsule();
    void bakeArtwork(Cell& cell) const;
    void rebakeSprites();
    void prepareText(Cell& cell, const wstring& text, int maxWidth);
    void beginReveal();
    void setHot(int index);
    void moveFocus(UINT key);
    void render();
    void present();
    void animate();
    void refreshItems(UINT_PTR generation);
    void setTooltip();
    void notifyDock() const;
    int hit(POINT p) const;
    void activate(int index);
    static void enumerate(std::shared_ptr<Job> job, fs::path folder, int limit, FolderSort sort, HWND target);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);

  public:
    static constexpr UINT changed = WM_APP + 68;
    ~FolderStack();
    bool open(HWND dock, HWND controller, int index, fs::path path, RECT workArea, RECT iconAnchor,
              int dockSide, float scale, bool dark, bool animate, Options options,
              std::function<void(const fs::path&)> launch);
    void setDark(bool dark);
    bool shown() const { return window && !retiring; }
    HWND handle() const { return shown() ? window : nullptr; }
    bool sourceIs(HWND dock) const { return shown() && source == dock; }
    bool openedAt(HWND dock, int index) const { return sourceIs(dock) && tile == index; }
    void outsideClick(POINT p);
    void dismiss();
    void close();
    static integration::Icon activeFolderIcon(const integration::Icon& source, bool dark = true);
};
