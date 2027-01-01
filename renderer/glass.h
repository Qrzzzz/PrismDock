#pragma once
#include "core/base.h"
#include <d3d11.h>
#include <dxgi1_5.h>
#include <dcomp.h>
#include <wincodec.h>
#include <condition_variable>

using IconColor = std::array<float, 3>;
struct Reflection {
    IconColor first;
    float center;
    IconColor second;
    float inverseRadius;
};
struct Params {
    float w, h, x, y, rx, ry, r, a, mx, my, bend, blur, dark, tint, live, dpi;
    float separator{}, vertical{}, inward{-1}, pad{};
    Reflection reflections[3]{};
};
struct Sprite {
    HICON icon;
    float x, y, size;
    int running;
    float opacity = 1;
    std::shared_ptr<void> owner;
    int front = -1;
    bool more = false;
    int progress = -1;
    float reflection = 0;
    bool squircle = false;
    void marks(float dpi, bool vertical, float inward, bool dark, const auto& draw) const {
        if (more) {
            float d = size * .105f;
            for (int i = -1; i <= 1; ++i)
                draw(x + i * size * .22f, y, d, d, dark ? RGB(247, 249, 252) : RGB(39, 48, 60));
            return;
        }
        if (progress >= 0) {
            float width = size * .78f, thick = std::max(3.f, dpi * 3.4f), y0 = y + size * .39f;
            draw(x, y0, width, thick + 2, RGB(31, 40, 57));
            if (progress > 0) {
                float fill = std::max(thick, (width - 2) * progress * .01f);
                draw(x - (width - 2 - fill) / 2, y0, fill, thick, RGB(95, 217, 246));
            }
        }
        if (!running)
            return;
        // Keep short segments legible on crowded displays, grouping adjacent windows if necessary.
        int n = std::min(running, std::max(1, int(size * .84f / (5 * dpi))));
        float thick = running == 1 ? 4 * dpi : std::max(2.f, 2.6f * dpi);
        float width = running == 1 ? thick : std::min(size * .84f, (9 + n * 6.f) * dpi);
        float gap = 2 * dpi, step = (width + gap) / n;
        float out = -inward * (size * .5f + 4 * dpi);
        for (int i = 0; i < n; ++i) {
            float pos = (i - (n - 1) * .5f) * step;
            bool active = front >= 0 && front * n / running == i;
            auto color = active ? (dark ? RGB(78, 173, 255) : RGB(0, 105, 226))
                                : (dark ? RGB(177, 182, 190) : RGB(105, 112, 122));
            if (vertical)
                draw(x + out, y + pos, thick, step - gap, color);
            else
                draw(x + pos, y + out, step - gap, thick, color);
        }
    }
};
void applySolidSquareSquircle(BYTE* buf, UINT w, UINT h);
class Glass {
    friend struct OpticalTest;
    HWND window{};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGIOutput1> output;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID3D11Texture2D> back, scene, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11VertexShader> iconVS;
    ComPtr<ID3D11PixelShader> convert, iconPS;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11Buffer> spriteConstants;
    ComPtr<ID3D11RenderTargetView> converted;
    ComPtr<ID3D11Texture2D> linear;
    ComPtr<ID3D11ShaderResourceView> linearView;
    float white = 1.f;
    ComPtr<IWICImagingFactory> imaging;
    struct Bitmap {
        HICON icon;
        std::weak_ptr<void> owner;
        ComPtr<ID3D11ShaderResourceView> view;
        std::array<IconColor, 4> colors; // left, right, top, bottom
        bool squircle = false;
    };
    vector<Bitmap> cache;
    // The UI hands off only the latest frame; never queue a backlog behind Present.
    struct Frame {
        Params params{};
        vector<Sprite> sprites;
        bool dump{};
    } queued;
    std::thread presenter;
    std::mutex frameLock;
    std::condition_variable frameReady;
    bool dirtyFrame{}, closing{};
    enum class Sampling { Paused, AwaitFrame, Requested, Running };
    Sampling sampling = Sampling::Paused;
    bool excluded{}; // Window-thread state, retained while an exit animation can still reverse.
    RECT nextArea{};
    bool nextEco{};
    void captureLoop();
    void openCapture();
    void render();
    RECT samples{}, pending{};
    bool limitCapture = false;
    std::condition_variable resume;
    RECT region{};
    std::thread capture;
    std::atomic<bool> stopping{}, posted{};
    std::mutex pixels;
    bool fp16 = false;
    ComPtr<IDXGIAdapter1> adapter;
    std::atomic<bool> live = false;
    int width{}, height{};
    void worker(ComPtr<IDXGIOutputDuplication>, ComPtr<ID3D11DeviceContext>, ComPtr<ID3D11Texture2D>);
    Bitmap* bitmap(const Sprite&);
    void upload(const Params&);
    void save(ID3D11Texture2D*, const wchar_t*);

  public:
    ~Glass();
    void prepare(HMONITOR, RECT);
    void init(HWND, HMONITOR, RECT);
    bool start(RECT area = {}, bool eco = false);
    bool ready() const { return live.load(); }
    void pause() {
        std::lock_guard lock(frameLock);
        sampling = Sampling::Paused;
        stopping = true;
        resume.notify_one();
    }
    void stop();
    void discardCapture() {
        stop();
        live = false;
        posted = false;
    }
    void submit(const Params&, const vector<Sprite>&, bool dump);
    void draw(Params, const vector<Sprite>&, bool dump = false, bool debug = false);
};
