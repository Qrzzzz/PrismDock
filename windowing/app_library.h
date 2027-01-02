#pragma once
#include "animation/motion.h"
#include "core/config.h"
#include "renderer/glass.h"
#include "shell/integration.h"

class AppLibrary {
  public:
    enum class Category : int {
        Social = 0,       // 社交与通讯
        Browser = 1,      // 浏览与网络
        Productivity = 2, // 效率与办公
        Developer = 3,    // 开发与终端
        Media = 4,        // 影音与创作
        Games = 5,        // 游戏与娱乐
        System = 6,       // 系统与工具
        Other = 7,        // 其他
        Count = 8
    };

    struct AppEntry {
        Pin pin;
        wstring displayName;
        wstring targetPath;
        wstring startMenuFolder;
        wstring searchTokens;
        Category category = Category::Other;
        bool isSteam = false;
        bool pinned = false;
        integration::Icon icon;
    };

    struct Callbacks {
        std::function<void(const Pin&)> launch;
        std::function<void(const Pin&)> pinToDock;
        std::function<bool(const Pin&)> isPinned;
        std::function<void()> onStateChanged;
    };

    AppLibrary();
    ~AppLibrary();

    // Classification, filtering, search, and entry-icon helpers
    static const wchar_t* categoryKey(Category category);
    static bool isNoiseApp(const wstring& name, const wstring& path, const wstring& targetPath);
    static Category classifyApp(const wstring& name, const wstring& path, const wstring& targetPath,
                                const wstring& startMenuFolder, bool isSteam);
    static wstring buildSearchTokens(const wstring& displayName, const wstring& path,
                                     const wstring& targetPath);
    static int fuzzyScore(const wstring& query, const wstring& displayName, const wstring& searchTokens);
    integration::Icon entryIcon(bool dark, bool squircleIcons, const vector<integration::Icon>& dockIcons);

    // Lifecycle & frame pacing
    bool toggle(HMONITOR monitor, HWND ownerDock, bool dark, bool animate, const DockVisual& visual, int hz,
                float dpi, Callbacks callbacks);
    void dismiss();
    void close();
    bool shown() const;
    bool active() const;
    void setDark(bool dark);
    double advance(double now);

    // Offscreen render helper for automated visual verification
    bool renderSnapshot(int width, int height, float dpi, bool dark, const vector<AppEntry>& sampleApps,
                        const wstring& query, int expandedCategoryIndex, const fs::path& outPngPath);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
