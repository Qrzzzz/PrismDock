#pragma once
#include "core/base.h"
#include <d3d11.h>
#include <dxgi1_5.h>
#include <dcomp.h>

struct Params {
    float w, h, x, y, rx, ry, r, a, mx, my, bend, blur, dark, tint, live, dpi;
    float separator{}, vertical{}, pad[2]{};
};
struct Sprite {
    HICON icon;
    float x, y, size;
    bool running;
    float opacity = 1;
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
    vector<std::pair<HICON, ComPtr<ID3D11ShaderResourceView>>> cache;
    RECT region{};
    std::thread capture;
    std::atomic<bool> stopping{}, posted{};
    std::mutex pixels;
    bool fp16 = false;
    ComPtr<IDXGIAdapter1> adapter;
    std::atomic<bool> live = false;
    int width{}, height{};
    void worker(ComPtr<IDXGIOutputDuplication>, ComPtr<ID3D11DeviceContext>, ComPtr<ID3D11Texture2D>);
    ID3D11ShaderResourceView* bitmap(HICON);
    void upload(const Params&);
    void save(ID3D11Texture2D*, const wchar_t*);

  public:
    ~Glass() { stop(); }
    void init(HWND, HMONITOR, RECT);
    bool start();
    bool ready() const { return live.load(); }
    void pause(){stopping=true;}
    void stop();
    void invalidate() { cache.clear(); }
    void draw(Params, const vector<Sprite>&, bool dump = false, bool debug = false);
};
