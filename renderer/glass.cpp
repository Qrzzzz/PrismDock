#include "glass.h"
#include <wincodec.h>
#include <string_view>
#include <d3d11_4.h>
#include "glass_bytecode.h"

static float sdrScale(const wchar_t* name) {
    UINT n=0,m=0;
    if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&n,&m)!=ERROR_SUCCESS)return 1;
    vector<DISPLAYCONFIG_PATH_INFO> paths(n);
    vector<DISPLAYCONFIG_MODE_INFO> modes(m);
    if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&n,paths.data(),&m,modes.data(),nullptr)!=ERROR_SUCCESS)return 1;
    for(UINT i=0;i<n;i++){
        auto& p=paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof source,p.sourceInfo.adapterId,p.sourceInfo.id};
        if(DisplayConfigGetDeviceInfo(&source.header)!=ERROR_SUCCESS||_wcsicmp(name,source.viewGdiDeviceName))continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL info{};
        info.header={DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL,sizeof info,p.targetInfo.adapterId,p.targetInfo.id};
        if(DisplayConfigGetDeviceInfo(&info.header)==ERROR_SUCCESS&&info.SDRWhiteLevel>=1000)
            return 1000.f/info.SDRWhiteLevel;
    }
    return 1;
}
void Glass::prepare(HMONITOR monitor, RECT rect) {
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;
    ComPtr<IDXGIFactory2> factory;
    check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));

    DXGI_OUTPUT_DESC desc{};
    for (UINT i = 0; !output && factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; i++) {
        ComPtr<IDXGIOutput> o;
        for (UINT j = 0; adapter->EnumOutputs(j, o.ReleaseAndGetAddressOf()) == S_OK; j++) {
            check(o->GetDesc(&desc));
            if (desc.Monitor == monitor) {
                check(o.As(&output));
                break;
            }
        }
    }
    if (!output)
        throw HRESULT(E_FAIL);
    region = rect;
    OffsetRect(&region, -desc.DesktopCoordinates.left, -desc.DesktopCoordinates.top);
    check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                            nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx));
    DXGI_SWAP_CHAIN_DESC1 s{};
    s.Width = width;
    s.Height = height;
    s.BufferCount = 2;
    s.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    s.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    s.SampleDesc.Count = 1;
    s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    check(factory->CreateSwapChainForComposition(dev.Get(), &s, nullptr, &swap));
    check(swap->GetBuffer(0, IID_PPV_ARGS(&back)));
    check(dev->CreateRenderTargetView(back.Get(), nullptr, &rtv));
    D3D11_TEXTURE2D_DESC t{};
    back->GetDesc(&t);
    t.BindFlags = D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    t.MiscFlags = 0;
    check(dev->CreateTexture2D(&t,nullptr,&scene));
    check(dev->CreateShaderResourceView(scene.Get(),nullptr,&srv));
    check(dev->CreateRenderTargetView(scene.Get(),nullptr,&converted));
    white=sdrScale(desc.DeviceName);
    check(dev->CreateVertexShader(vsBytes,sizeof vsBytes,nullptr,&vs));
    check(dev->CreatePixelShader(psBytes,sizeof psBytes,nullptr,&ps));
    check(dev->CreateVertexShader(iconVSBytes,sizeof iconVSBytes,nullptr,&iconVS));
    check(dev->CreatePixelShader(iconPSBytes,sizeof iconPSBytes,nullptr,&iconPS));
    check(dev->CreatePixelShader(convertPSBytes,sizeof convertPSBytes,nullptr,&convert));
    D3D11_BLEND_DESC mix{};
    auto& rt=mix.RenderTarget[0];rt.BlendEnable=TRUE;
    rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
    rt.SrcBlend=rt.SrcBlendAlpha=D3D11_BLEND_ONE;
    rt.DestBlend=rt.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
    rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
    check(dev->CreateBlendState(&mix,&blend));
    D3D11_BUFFER_DESC b{};
    b.ByteWidth = sizeof(Params);
    b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(dev->CreateBuffer(&b, nullptr, &constants));
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    check(dev->CreateSamplerState(&sd, &sampler));
    b.ByteWidth=32;
    check(dev->CreateBuffer(&b,nullptr,&spriteConstants));
    // Duplication and rendering share the immediate context, including implicit driver calls.
    ComPtr<ID3D11Multithread> guard;
    if (desc.Rotation == DXGI_MODE_ROTATION_IDENTITY && SUCCEEDED(ctx.As(&guard)))
        guard->SetMultithreadProtected(TRUE);
    if (!guard || !guard->GetMultithreadProtected())
        output.Reset();
}
void Glass::init(HWND h, HMONITOR monitor, RECT rect) {
    if (!dev)
        prepare(monitor, rect);
    window = h;
    ComPtr<IDXGIDevice> dx;
    check(dev.As(&dx));
    check(DCompositionCreateDevice(dx.Get(), IID_PPV_ARGS(&comp)));
    check(comp->CreateTargetForHwnd(h, TRUE, &target));
    check(comp->CreateVisual(&visual));
    check(visual->SetContent(swap.Get()));
    check(target->SetRoot(visual.Get()));
    check(comp->Commit());
}
bool Glass::start(RECT area, bool eco) {
    {
        std::lock_guard lock(frameLock);
        if (sampling != Sampling::Paused)
            return true;
    }
    if (!output || (!excluded && !SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE))) {
        logEvent(L"affinity/rotation fallback " + std::to_wstring(GetLastError()));
        return false;
    }
    excluded = true;
    if (!capture.joinable())
        capture = std::thread(&Glass::captureLoop, this);
    std::lock_guard lock(frameLock);
    nextArea = area;
    nextEco = eco;
    sampling = Sampling::AwaitFrame;
    return true;
}
void Glass::captureLoop() {
    for (;;) {
        {
            std::unique_lock lock(frameLock);
            resume.wait(lock, [&] { return closing || sampling == Sampling::Requested; });
            if (closing)
                return;
            sampling = Sampling::Running;
            stopping = false;
            limitCapture = nextEco;
            OffsetRect(&nextArea, region.left, region.top);
            if (!IntersectRect(&samples, &nextArea, &region))
                samples = region;
        }
        // Only this thread creates and releases duplication sessions. A quick reversal
        // can keep drawing the frozen texture while the previous session finishes.
        {
            std::lock_guard lock(pixels);
            posted = false;
            pending = {};
        }
        if (!stopping)
            openCapture();
    }
}
void Glass::openCapture() {
    ComPtr<IDXGIOutputDuplication> dup;
    ComPtr<ID3D11Texture2D> staging;
    D3D11_TEXTURE2D_DESC desc{};
    scene->GetDesc(&desc);
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<IDXGIOutput5> modern;
    DXGI_FORMAT formats[]{DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT};
    auto hr = output.As(&modern);
    if (SUCCEEDED(hr))
        hr = modern->DuplicateOutput1(dev.Get(), 0, 2, formats, &dup);
    if (SUCCEEDED(hr)) {
        DXGI_OUTDUPL_DESC d{};
        dup->GetDesc(&d);
        desc.Format = d.ModeDesc.Format;
    } else if (hr != E_ACCESSDENIED)
        hr = output->DuplicateOutput(dev.Get(), &dup);
    desc.Width = samples.right - samples.left;
    desc.Height = samples.bottom - samples.top;
    if (SUCCEEDED(hr))
        hr = dev->CreateTexture2D(&desc, nullptr, &staging);
    fp16 = desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (SUCCEEDED(hr) && fp16 && !linearView) {
        desc.Width = width;
        desc.Height = height;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.CPUAccessFlags = 0;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        hr = dev->CreateTexture2D(&desc, nullptr, linear.ReleaseAndGetAddressOf());
        if (SUCCEEDED(hr))
            hr = dev->CreateShaderResourceView(linear.Get(), nullptr, &linearView);
    }
    if (stopping)
        return;
    if (FAILED(hr)) {
        logEvent(L"duplication failed " + std::to_wstring(hr));
        PostMessageW(window, LOST, WPARAM(hr), CaptureFailed);
        return;
    }
    logEvent(L"capture format " + std::to_wstring(desc.Format) + L" SDR scale " + std::to_wstring(white));
    worker(dup, ctx, staging);
}
void Glass::stop() {
    pause();
    if (std::exchange(excluded, false))
        SetWindowDisplayAffinity(window, WDA_NONE);
}
void Glass::worker(ComPtr<IDXGIOutputDuplication> dup, ComPtr<ID3D11DeviceContext> copy,
                   ComPtr<ID3D11Texture2D> staging) {
    D3D11_TEXTURE2D_DESC fmt{};staging->GetDesc(&fmt);
    size_t pitch = size_t(fmt.Width) * (fmt.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4);
    // Fingerprint complete native rows, including FP16 samples. Keep the image itself on the GPU.
    vector<size_t> rows(fmt.Height);
    double nextSample = 0;
    vector<RECT> dirty;
    vector<DXGI_OUTDUPL_MOVE_RECT> moves;
    bool first = true;
    int copied=0,received=0;double since=seconds();
    try {
        while (!stopping) {
            DXGI_OUTDUPL_FRAME_INFO info{};
            ComPtr<IDXGIResource> frame;
            auto hr = dup->AcquireNextFrame(32, &info, &frame);
            if (hr == DXGI_ERROR_WAIT_TIMEOUT)
                continue;
            check(hr);
            if(trace&&seconds()-since>=3){
                logEvent(L"received "+std::to_wstring(received)+L" roi "+std::to_wstring(copied));
                since=seconds();copied=received=0;
            }
            ++received;
            // A new duplication session can first report a pointer-only frame.
            // It has no desktop pixels and must not seed the scene or row cache.
            if (!info.LastPresentTime.QuadPart) {
                dup->ReleaseFrame();
                continue;
            }
            // Keep the original full-row fingerprint. Only copy/map the affected scanlines.
            LONG top = samples.bottom, bottom = samples.top;
            auto include = [&](RECT r) {
                RECT part{};
                if (IntersectRect(&part, &r, &samples)) {
                    top = std::min(top, part.top);
                    bottom = std::max(bottom, part.bottom);
                }
            };
            if (first)
                include(region);
            else {
                UINT bytes = 0;
                dirty.resize(info.TotalMetadataBufferSize / sizeof(RECT) + 1);
                moves.resize(info.TotalMetadataBufferSize / sizeof(moves[0]) + 1);
                if (!info.TotalMetadataBufferSize ||
                    FAILED(dup->GetFrameDirtyRects(UINT(dirty.size() * sizeof(RECT)), dirty.data(), &bytes)))
                    include(region);
                else
                    for (size_t i = 0; i < bytes / sizeof(RECT); ++i)
                        include(dirty[i]);
                if (top != samples.top || bottom != samples.bottom) {
                    if (FAILED(dup->GetFrameMoveRects(UINT(moves.size() * sizeof(moves[0])), moves.data(),
                                                      &bytes)))
                        include(region);
                    else
                        for (size_t i = 0; i < bytes / sizeof(moves[0]); ++i)
                            include(moves[i].DestinationRect);
                }
            }
            if (top < bottom && !stopping) {
                ++copied;
                ComPtr<ID3D11Texture2D> src;
                check(frame.As(&src));

                D3D11_BOX box{UINT(samples.left), UINT(top), 0, UINT(samples.right), UINT(bottom), 1};
                copy->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, src.Get(), 0, &box);
                D3D11_MAPPED_SUBRESOURCE map{};
                check(copy->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map));
                bool changed = first;
                for (int j = 0; j < bottom - top; j++) {
                    auto row = static_cast<const char*>(map.pData) + size_t(j) * map.RowPitch;
                    auto key = std::hash<std::string_view>{}({row, pitch});
                    changed |= std::exchange(rows[top - samples.top + j], key) != key;
                }
                copy->Unmap(staging.Get(), 0);
                if (changed && !stopping) {
                    std::lock_guard lock(pixels);
                    if (first)
                        box = {UINT(region.left),  UINT(region.top),    0,
                               UINT(region.right), UINT(region.bottom), 1};
                    copy->CopySubresourceRegion(fp16 ? linear.Get() : scene.Get(), 0, box.left - region.left,
                                                box.top - region.top, 0, src.Get(), 0, &box);
                    RECT copyRect{LONG(box.left) - region.left, LONG(box.top) - region.top,
                                  LONG(box.right) - region.left, LONG(box.bottom) - region.top};
                    if (fp16)
                        UnionRect(&pending, &pending, &copyRect);
                    live = true;
                    first = false;
                    if (!posted.exchange(true))
                        PostMessageW(window, FRAME, 0, 0);
                }
            }
            if (limitCapture && top < bottom) {
                // Hold the current frame while DXGI accumulates the next set of dirty rectangles.
                double now = seconds();
                nextSample = std::max(nextSample + 1. / 30, now);
                std::unique_lock lock(frameLock);
                resume.wait_for(lock, std::chrono::duration<double>(nextSample - now),
                                [this] { return stopping.load(); });
            }
            dup->ReleaseFrame();
        }
    } catch (HRESULT hr) {
        if (!stopping)
            PostMessageW(window, LOST, WPARAM(hr), hr == DXGI_ERROR_ACCESS_LOST ? CaptureLost : DeviceLost);
    }
}
// Sample the premultiplied icon once at upload. Saturated pixels carry more weight
// than white margins, while monochrome artwork contributes only a faint glint.
static std::array<IconColor, 4> iconColors(const BYTE* pixels, UINT w, UINT h) {
    std::array<IconColor, 4> colors{};
    float weights[4]{};
    UINT dx = std::max(1u, w / 24), dy = std::max(1u, h / 24);
    for (UINT y = dy / 2; y < h; y += dy)
        for (UINT x = dx / 2; x < w; x += dx) {
            auto p = pixels + 4 * (y * w + x);
            if (p[3] < 96)
                continue;
            auto [lo, hi] = std::minmax({p[0], p[1], p[2]});
            float weight = (hi - lo) + .08f * p[3];
            for (int side : {int(x >= w / 2), 2 + int(y >= h / 2)}) {
                for (int i = 0; i < 3; ++i)
                    colors[side][i] += p[2 - i] * weight;
                weights[side] += p[3] * weight;
            }
        }
    for (int i = 0; i < 4; ++i) {
        auto& rgb = colors[i];
        if (!weights[i])
            continue;
        auto [lo, hi] = std::minmax({rgb[0], rgb[1], rgb[2]});
        float chroma = (hi - lo) / weights[i];
        float gain = std::min(1.f, .10f + 2.5f * chroma);
        for (auto& channel : rgb)
            channel = gain * (.22f + .78f * (channel - lo) / std::max(hi - lo, 1.f));
    }
    return colors;
}
void applySolidSquareSquircle(BYTE* buf, UINT w, UINT h) {
    if (w < 16 || h < 16)
        return;
    auto alphaAt = [&](int x, int y) -> BYTE { return buf[(size_t(y) * w + x) * 4 + 3]; };
    int minX = int(w), minY = int(h), maxX = -1, maxY = -1;
    for (int y = 0; y < int(h); ++y) {
        for (int x = 0; x < int(w); ++x) {
            if (alphaAt(x, y) >= 200) {
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return;
    int bw = maxX - minX + 1, bh = maxY - minY + 1;
    if (bw < 16 || bh < 16)
        return;
    // Gate 1: Strict 1:1 aspect ratio (<= 2% tolerance) — excludes rectangles and banners.
    if (std::abs(bw - bh) > std::max(1, std::min(bw, bh) / 50))
        return;
    // Gate 2: Solid opaque fill rate >= 98.5% inside bounding box — excludes transparent/irregular/circular icons.
    int total = bw * bh, opaque = 0;
    for (int y = minY; y <= maxY; ++y)
        for (int x = minX; x <= maxX; ++x)
            if (alphaAt(x, y) >= 245)
                ++opaque;
    if (opaque * 1000 < total * 985)
        return;
    // Gate 3: All 4 sharp corners must be opaque — excludes icons that are already rounded.
    int inset = std::max(1, std::min(bw, bh) / 64);
    int probe = std::max(2, std::min(bw, bh) / 48);
    auto solidCorner = [&](int cx, int cy) {
        for (int dy = 0; dy < probe; ++dy)
            for (int dx = 0; dx < probe; ++dx)
                if (alphaAt(cx + dx, cy + dy) < 240)
                    return false;
        return true;
    };
    if (!solidCorner(minX + inset, minY + inset) ||
        !solidCorner(maxX - inset - probe + 1, minY + inset) ||
        !solidCorner(minX + inset, maxY - inset - probe + 1) ||
        !solidCorner(maxX - inset - probe + 1, maxY - inset - probe + 1))
        return;
    // Gate 4: No significant artwork outside the solid square bounding box.
    int padMinX = std::max(0, minX - 2), padMaxX = std::min(int(w) - 1, maxX + 2);
    int padMinY = std::max(0, minY - 2), padMaxY = std::min(int(h) - 1, maxY + 2);
    int outside = 0;
    for (int y = 0; y < int(h); ++y) {
        for (int x = 0; x < int(w); ++x) {
            if (x >= padMinX && x <= padMaxX && y >= padMinY && y <= padMaxY)
                continue;
            if (alphaAt(x, y) >= 48)
                ++outside;
        }
    }
    if (outside * 200 > total)
        return;
    // Apply G2-continuous Apple Squircle mask (n = 3.25, k = 1.524954, R = 0.2237 * side) with 1px AA and subtle inner rim.
    constexpr float kN = 3.25f;
    constexpr float kScale = 1.524954f; // (1 - sqrt(0.5)) / (1 - 2^(-1/3.25))
    float cx = (minX + maxX + 1) * 0.5f, cy = (minY + maxY + 1) * 0.5f;
    float hx = bw * 0.5f, hy = bh * 0.5f;
    float r = 0.2237f * float(std::min(bw, bh));
    float reff = std::min(r * kScale, std::min(hx, hy));
    for (int y = minY; y <= maxY; ++y) {
        float py = (y + 0.5f) - cy;
        float qy = std::fabs(py) - hy + reff;
        for (int x = minX; x <= maxX; ++x) {
            float px = (x + 0.5f) - cx;
            float qx = std::fabs(px) - hx + reff;
            if (qx <= 0.f && qy <= 0.f && std::max(qx, qy) <= reff - 1.5f)
                continue;
            float d;
            if (qx <= 0.f && qy <= 0.f) {
                d = std::max(qx, qy) - reff;
            } else {
                float ax = std::max(qx, 0.f), ay = std::max(qy, 0.f);
                if (std::min(ax, ay) <= 1e-5f) {
                    d = std::max(ax, ay) - reff;
                } else {
                    float sum = std::pow(ax, kN) + std::pow(ay, kN);
                    float lp = std::pow(sum, 1.f / kN);
                    float gx = std::pow(ax, kN - 1.f), gy = std::pow(ay, kN - 1.f);
                    float gradMag = std::hypot(gx, gy) / std::max(std::pow(sum, (kN - 1.f) / kN), 1e-6f);
                    d = (lp - reff) / std::max(gradMag, 0.5f);
                }
            }
            float cov = std::clamp(0.5f - d, 0.f, 1.f);
            BYTE* pxPtr = buf + (size_t(y) * w + x) * 4;
            if (cov <= 0.f) {
                pxPtr[0] = pxPtr[1] = pxPtr[2] = pxPtr[3] = 0;
                continue;
            }
            float newA = pxPtr[3] * cov;
            float rim = std::clamp(1.f - std::fabs(d + 0.6f) / 0.85f, 0.f, 1.f) * cov;
            float boost = rim * (0.04f + 0.045f * std::clamp(-py / hy, 0.f, 1.f)) * newA;
            for (int c = 0; c < 3; ++c)
                pxPtr[c] = BYTE(std::clamp(pxPtr[c] * cov + boost, 0.f, newA) + 0.5f);
            pxPtr[3] = BYTE(std::clamp(newA, 0.f, 255.f) + 0.5f);
        }
    }
}
Glass::Bitmap* Glass::bitmap(const Sprite& sprite) {
    HICON icon = sprite.icon;
    for (auto& item : cache)
        if (item.icon == icon && item.squircle == sprite.squircle)
            return &item;
    ComPtr<IWICBitmap> b;
    ComPtr<IWICFormatConverter> c;
    if (!imaging && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                            IID_PPV_ARGS(&imaging))))
        return nullptr;
    if (FAILED(imaging->CreateBitmapFromHICON(icon, &b)) || FAILED(imaging->CreateFormatConverter(&c)))
        return nullptr;
    if(FAILED(c->Initialize(b.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return nullptr;
    D3D11_TEXTURE2D_DESC d{};
    if(FAILED(c->GetSize(&d.Width,&d.Height)))return nullptr;
    vector<BYTE> buf(size_t(d.Width)*d.Height*4);
    if(FAILED(c->CopyPixels(nullptr,4*d.Width,UINT(buf.size()),buf.data())))return nullptr;
    if (sprite.squircle)
        applySolidSquareSquircle(buf.data(), d.Width, d.Height);
    d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.Usage=D3D11_USAGE_IMMUTABLE;
    ComPtr<ID3D11Texture2D> tex;ComPtr<ID3D11ShaderResourceView> view;
    D3D11_SUBRESOURCE_DATA data{buf.data(),d.Width*4,0};
    // Downsample large application artwork once, then sample the right level as the Dock zooms.
    if (d.Width >= 128 && d.Height >= 128) {
        d.MipLevels = 0;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags |= D3D11_BIND_RENDER_TARGET;
        d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        check(dev->CreateTexture2D(&d, nullptr, &tex));
        ctx->UpdateSubresource(tex.Get(), 0, nullptr, data.pSysMem, data.SysMemPitch, 0);
    } else
        check(dev->CreateTexture2D(&d, &data, &tex));
    check(dev->CreateShaderResourceView(tex.Get(), nullptr, &view));
    if (!d.MipLevels)
        ctx->GenerateMips(view.Get());
    cache.push_back({icon, sprite.owner, view, iconColors(buf.data(), d.Width, d.Height), sprite.squircle});
    return &cache.back();
}
void Glass::save(ID3D11Texture2D* src, const wchar_t* path) {
    if(!readback){
        D3D11_TEXTURE2D_DESC d{};scene->GetDesc(&d);d.BindFlags=0;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(dev->CreateTexture2D(&d,nullptr,&readback));
    }
    ctx->CopyResource(readback.Get(), src);
    D3D11_MAPPED_SUBRESOURCE m{};
    check(ctx->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &m));
    BITMAPINFOHEADER bi{sizeof bi, width, -height, 1, 32, BI_RGB};
    BITMAPFILEHEADER bf{0x4d42, DWORD(54 + width * height * 4), 0, 0, 54};
    std::ofstream out(folder() / path, std::ios::binary);
    out.write((char*)&bf, sizeof bf).write((char*)&bi, sizeof bi);
    for (int y = 0; y < height; y++)
        out.write((char*)m.pData + y * m.RowPitch, width * 4);
    ctx->Unmap(readback.Get(), 0);
}
void Glass::upload(const Params& u){
    if(!posted.exchange(false)||!fp16)return;
    auto r = std::exchange(pending, RECT{});
    D3D11_VIEWPORT cropped{
        float(r.left), float(r.top), float(r.right - r.left), float(r.bottom - r.top), 0, 1};
    ctx->RSSetViewports(1, &cropped);
    Params p=u;p.live=white;
    ctx->UpdateSubresource(constants.Get(),0,nullptr,&p,0,0);
    ctx->OMSetRenderTargets(1,converted.GetAddressOf(),nullptr);
    ctx->PSSetShader(convert.Get(),nullptr,0);ctx->PSSetShaderResources(0,1,linearView.GetAddressOf());
    ctx->Draw(3,0);
}
Glass::~Glass() {
    {
        std::lock_guard lock(frameLock);
        closing = true;
    }
    frameReady.notify_one();
    stop();
    if (presenter.joinable())
        presenter.join();
    if (capture.joinable())
        capture.join();
}
void Glass::submit(const Params& params, const vector<Sprite>& sprites, bool dump) {
    if (!presenter.joinable())
        presenter = std::thread(&Glass::render, this);
    {
        std::lock_guard lock(frameLock);
        queued.params = params;
        queued.sprites = sprites;
        queued.dump |= dump;
        dirtyFrame = true;
    }
    frameReady.notify_one();
}
void Glass::render() {
    auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Frame frame;
    for (;;) {
        {
            std::unique_lock lock(frameLock);
            frameReady.wait(lock, [&] { return dirtyFrame || closing; });
            if (closing)
                break;
            std::swap(frame, queued);
            queued.dump = dirtyFrame = false;
        }
        try {
            draw(frame.params, frame.sprites, frame.dump, frame.dump);
        } catch (HRESULT hr) {
            PostMessageW(window, LOST, WPARAM(hr), DeviceLost);
            break;
        }
        frame.sprites.clear();
        // Present the reveal before DuplicateOutput can occupy the graphics driver.
        std::lock_guard lock(frameLock);
        if (sampling == Sampling::AwaitFrame) {
            sampling = Sampling::Requested;
            resume.notify_one();
        }
    }
    imaging.Reset();
    if (SUCCEEDED(com))
        CoUninitialize();
}
void Glass::draw(Params u,const vector<Sprite>& icons,bool dump,bool debug){
    std::erase_if(cache, [](auto& item) { return item.owner.expired(); });
    // Limit the shader work regardless of the number of pins or animated tiles.
    const Sprite* sources[3]{};
    for (auto& s : icons) {
        if (!s.icon || s.reflection <= 0 || s.size <= 0)
            continue;
        const Sprite* candidate = &s;
        for (auto& slot : sources) {
            if (!slot || slot->reflection < candidate->reflection)
                std::swap(slot, candidate);
            if (!candidate)
                break;
        }
    }
    for (int i = 0; i < 3 && sources[i]; ++i) {
        auto& s = *sources[i];
        if (auto image = bitmap(s)) {
            int axis = u.vertical ? 2 : 0;
            auto& out = u.reflections[i];
            out.center = u.vertical ? s.y : s.x;
            out.inverseRadius = .80f / s.size;
            for (int k = 0; k < 3; ++k) {
                out.first[k] = image->colors[axis][k] * s.reflection * s.opacity;
                out.second[k] = image->colors[axis + 1][k] * s.reflection * s.opacity;
            }
        }
    }
    std::unique_lock lock(pixels);
    D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
    u.live=live?1.f:0.f;upload(u);
    ctx->RSSetViewports(1, &viewport);
    ctx->UpdateSubresource(constants.Get(),0,nullptr,&u,0,0);
    ctx->OMSetRenderTargets(1,rtv.GetAddressOf(),nullptr);
    ctx->PSSetShader(ps.Get(),nullptr,0);ctx->PSSetShaderResources(0,1,srv.GetAddressOf());ctx->Draw(3,0);
    ID3D11ShaderResourceView* none=nullptr;ctx->PSSetShaderResources(0,1,&none);
    if (dump && live) {
        save(scene.Get(), L"source.bmp");
        save(back.Get(), L"glass.bmp");
    }
    lock.unlock();
    ctx->OMSetBlendState(blend.Get(),nullptr,~0u);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(iconVS.Get(),nullptr,0);ctx->PSSetShader(iconPS.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(0,1,constants.GetAddressOf());
    ctx->VSSetConstantBuffers(1,1,spriteConstants.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,spriteConstants.GetAddressOf());
    for(auto& i:icons){
        if (i.icon)
            if (auto image = bitmap(i)) {
                auto view = image->view.Get();
                float params[8]{i.x - i.size * .5f, i.y - i.size * .5f, i.size, i.opacity};
                ctx->UpdateSubresource(spriteConstants.Get(), 0, nullptr, params, 0, 0);
                ctx->PSSetShaderResources(0, 1, &view);
                ctx->Draw(4, 0);
            }
        if (i.opacity > 0)
            i.marks(u.dpi, u.vertical, u.inward, u.dark, [&](float x, float y, float w, float h, COLORREF c) {
                float params[8]{x - w / 2,
                                y - h / 2,
                                w,
                                h,
                                GetRValue(c) / 255.f,
                                GetGValue(c) / 255.f,
                                GetBValue(c) / 255.f,
                                i.opacity};
                ctx->UpdateSubresource(spriteConstants.Get(), 0, nullptr, params, 0, 0);
                ctx->Draw(4, 0);
            });
    }
    ctx->PSSetShaderResources(0,1,&none);
    ctx->OMSetRenderTargets(0,nullptr,nullptr);
    if (debug)
        save(back.Get(), L"surface.bmp");
    check(swap->Present(0, 0));
}
