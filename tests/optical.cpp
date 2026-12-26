#include "renderer/glass.h"
#include <cstdio>
struct OpticalTest {
    static int run() {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        CoInitialize(nullptr);
        constexpr int w = 600, h = 160;
        auto win = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, L"STATIC", L"OpticalTest", WS_POPUP, 0, 0, w, h,
                                   nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Glass g;
        g.init(win, MonitorFromWindow(win, MONITOR_DEFAULTTOPRIMARY), {0, 0, w, h});
        vector<DWORD> px(w * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                px[y * w + x] = (y % 24 < 4 ? 0xfffe5424 : x % 32 < 16 ? 0xff315bdf : 0xfff5f7fa);
        g.ctx->UpdateSubresource(g.scene.Get(), 0, nullptr, px.data(), w * 4, 0);
        g.live = true;
        Params u{w, h, 300, 80, 280, 60, 36, 1, 80, 25, 0, 0, 0, .08, 0, 1.5};
        g.draw(u, {}, true);
        auto get = []() {
            std::ifstream file(folder() / L"glass.bmp", std::ios::binary);
            file.seekg(54);
            vector<DWORD> data(600 * 160);
            file.read((char*)data.data(), data.size() * 4);
            return data;
        };
        auto ref = get();
        fs::copy_file(folder() / L"glass.bmp", folder() / L"control.bmp",
                      fs::copy_options::overwrite_existing);
        u.bend = 26;
        g.draw(u, {}, true);
        auto out = get();
        int edge = 0, center = 0;
        for (int y = 20; y < 140; y++)
            for (int x = 60; x < 540; x++) {
                int d = abs(int(ref[y * w + x] & 255) - int(out[y * w + x] & 255));
                if (d > 60) {
                    if (y < 36 || y >= 124)
                        edge++;
                    if (y >= 74 && y < 86)
                        center++;
                }
            }
        printf("Edge pixels with blue difference >60: %d/15360, center %d/5760\n", edge, center);
        return edge > 1800 && center < 350 ? 0 : 1;
    }
};
int wmain() {
    try {
        return OpticalTest::run();
    } catch (HRESULT e) {
        printf("HRESULT %lx\n", e);
        return 2;
    }
}
