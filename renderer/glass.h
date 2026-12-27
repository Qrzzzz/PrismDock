#pragma once
#include "core/base.h"
#include <d3d11.h>
#include <dxgi1_5.h>
#include <dcomp.h>
#include <wincodec.h>
#include <condition_variable>

struct Params {
    float w, h, x, y, rx, ry, r, a, mx, my, bend, blur, dark, tint, live, dpi;
    float separator{}, vertical{}, pad[2]{};
};
struct Sprite {
    HICON icon;
    float x, y, size;
    bool running;
    float opacity = 1;
    std::weak_ptr<void> owner;
};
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
    };
    vector<Bitmap> cache;
    RECT samples{}, pending{};
    bool limitCapture = false;
    std::condition_variable resume;
    std::mutex clockLock;
    RECT region{};
    std::thread capture;
    std::atomic<bool> stopping{}, posted{};
    std::mutex pixels;
    bool fp16 = false;
    ComPtr<IDXGIAdapter1> adapter;
    std::atomic<bool> live = false;
    int width{}, height{};
    void worker(ComPtr<IDXGIOutputDuplication>, ComPtr<ID3D11DeviceContext>, ComPtr<ID3D11Texture2D>);
    ID3D11ShaderResourceView* bitmap(const Sprite&);
    void upload(const Params&);
    void save(ID3D11Texture2D*, const wchar_t*);

  public:
    ~Glass() { stop(); }
    void init(HWND, HMONITOR, RECT);
    bool start(RECT area = {}, bool eco = false);
    bool ready() const { return live.load(); }
    void pause() {
        stopping = true;
        resume.notify_one();
    }
    void stop();
    void discardCapture() {
        stop();
        live = false;
        posted = false;
    }
    void draw(Params, const vector<Sprite>&, bool dump = false, bool debug = false);
};
