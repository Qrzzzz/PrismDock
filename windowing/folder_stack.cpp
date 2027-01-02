#include "folder_stack.h"
#include <commctrl.h>
#include <commoncontrols.h>
#include <wincodec.h>

namespace {
constexpr int explore = -2;
constexpr float pi = 3.14159265358979323846f;
constexpr float degToRad = pi / 180.f;

const wchar_t* emptyCaption(bool loading, bool unreadable) {
    if (loading)
        return i18n::tr(L"正在读取文件夹…");
    return unreadable ? i18n::tr(L"无法读取文件夹") : i18n::tr(L"此文件夹为空");
}

wstring folderDisplayName(fs::path path) {
    if (!path.has_filename())
        path = path.parent_path();
    if (path.empty())
        return {};
    if (path == path.root_path())
        return path.wstring();
    return path.filename().wstring();
}

HBITMAP zeroMask(int w, int h) {
    if (w <= 0 || h <= 0)
        return nullptr;
    int stride = ((w + 15) / 16) * 2;
    vector<BYTE> zeros(size_t(stride) * h, 0);
    return CreateBitmap(w, h, 1, 1, zeros.data());
}

float sdRoundBox(float px, float py, float bx, float by, float r) {
    float dx = std::fabs(px) - bx + r;
    float dy = std::fabs(py) - by + r;
    return std::hypot(std::max(dx, 0.f), std::max(dy, 0.f)) + std::min(std::max(dx, dy), 0.f) - r;
}

float sdSegment(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = denom > 0.f ? std::clamp((pax * bax + pay * bay) / denom, 0.f, 1.f) : 0.f;
    return std::hypot(pax - bax * h, pay - bay * h);
}

// Thin-line SDF folder + external-open arrow icon in normalized [-1, 1] space.
float sdFolderOpenIcon(float x, float y) {
    float d = 1e6f;
    // Folder outline with open top-right corner for the external arrow.
    d = std::min(d, sdSegment(x, y, -0.78f, -0.56f, -0.78f, 0.58f));
    d = std::min(d, sdSegment(x, y, -0.78f, 0.58f, 0.74f, 0.58f));
    d = std::min(d, sdSegment(x, y, 0.74f, 0.58f, 0.74f, 0.08f));
    d = std::min(d, sdSegment(x, y, -0.78f, -0.56f, -0.20f, -0.56f));
    d = std::min(d, sdSegment(x, y, -0.20f, -0.56f, 0.00f, -0.32f));
    d = std::min(d, sdSegment(x, y, 0.00f, -0.32f, 0.24f, -0.32f));
    // Crisp top-right external-open arrow.
    d = std::min(d, sdSegment(x, y, 0.20f, 0.06f, 0.76f, -0.50f));
    d = std::min(d, sdSegment(x, y, 0.36f, -0.50f, 0.76f, -0.50f));
    d = std::min(d, sdSegment(x, y, 0.76f, -0.50f, 0.76f, -0.10f));
    return d - 0.088f;
}

inline RGBQUAD makePremul(float r, float g, float b, float a) {
    return {BYTE(std::clamp(b + 0.5f, 0.f, 255.f)), BYTE(std::clamp(g + 0.5f, 0.f, 255.f)),
            BYTE(std::clamp(r + 0.5f, 0.f, 255.f)), BYTE(std::clamp(a * 255.f + 0.5f, 0.f, 255.f))};
}

inline void blendOver(RGBQUAD& dst, float sr, float sg, float sb, float sa) {
    if (sa <= 0.f)
        return;
    float inv = 1.f - sa;
    dst.rgbBlue = BYTE(std::clamp(sb + dst.rgbBlue * inv + 0.5f, 0.f, 255.f));
    dst.rgbGreen = BYTE(std::clamp(sg + dst.rgbGreen * inv + 0.5f, 0.f, 255.f));
    dst.rgbRed = BYTE(std::clamp(sr + dst.rgbRed * inv + 0.5f, 0.f, 255.f));
    dst.rgbReserved = BYTE(std::clamp(sa * 255.f + dst.rgbReserved * inv + 0.5f, 0.f, 255.f));
}

RECT rotatedBounds(float cx, float cy, float w, float h, float angle) {
    float c = std::fabs(std::cos(angle)), s = std::fabs(std::sin(angle));
    float hw = (w * c + h * s) * 0.5f;
    float hh = (w * s + h * c) * 0.5f;
    return {LONG(std::floor(cx - hw)), LONG(std::floor(cy - hh)), LONG(std::ceil(cx + hw)),
            LONG(std::ceil(cy + hh))};
}

void include(RECT& bounds, RECT part) {
    if (bounds.left == bounds.right && bounds.top == bounds.bottom)
        bounds = part;
    else
        UnionRect(&bounds, &bounds, &part);
}

bool hitRotatedBox(POINT p, float cx, float cy, float w, float h, float angle, float pad) {
    float dx = p.x + 0.5f - cx, dy = p.y + 0.5f - cy;
    float c = std::cos(angle), s = std::sin(angle);
    float lx = dx * c + dy * s;
    float ly = -dx * s + dy * c;
    return std::fabs(lx) <= w * 0.5f + pad && std::fabs(ly) <= h * 0.5f + pad;
}

float sampleMaskBilinear(const vector<uint8_t>& mask, int w, int h, float u, float v) {
    if (u < -0.5f || v < -0.5f || u > w - 0.5f || v > h - 0.5f)
        return 0.f;
    int x0 = int(std::floor(u)), y0 = int(std::floor(v));
    float fx = u - x0, fy = v - y0;
    auto at = [&](int x, int y) -> float {
        if (x < 0 || y < 0 || x >= w || y >= h)
            return 0.f;
        return mask[size_t(y) * w + x] * (1.f / 255.f);
    };
    float a = at(x0, y0) * (1.f - fx) + at(x0 + 1, y0) * fx;
    float b = at(x0, y0 + 1) * (1.f - fx) + at(x0 + 1, y0 + 1) * fx;
    return a * (1.f - fy) + b * fy;
}

void sampleBgraBilinear(const vector<RGBQUAD>& pixels, int w, int h, float u, float v, bool clampEdge,
                        float& r, float& g, float& b, float& a) {
    if (!clampEdge && (u < -0.5f || v < -0.5f || u > w - 0.5f || v > h - 0.5f)) {
        r = g = b = a = 0.f;
        return;
    }
    int x0 = int(std::floor(u)), y0 = int(std::floor(v));
    float fx = u - x0, fy = v - y0;
    auto at = [&](int x, int y) -> RGBQUAD {
        if (clampEdge) {
            x = std::clamp(x, 0, w - 1);
            y = std::clamp(y, 0, h - 1);
        } else if (x < 0 || y < 0 || x >= w || y >= h) {
            return {};
        }
        return pixels[size_t(y) * w + x];
    };
    RGBQUAD p00 = at(x0, y0), p10 = at(x0 + 1, y0), p01 = at(x0, y0 + 1), p11 = at(x0 + 1, y0 + 1);
    float w00 = (1.f - fx) * (1.f - fy), w10 = fx * (1.f - fy), w01 = (1.f - fx) * fy, w11 = fx * fy;
    b = p00.rgbBlue * w00 + p10.rgbBlue * w10 + p01.rgbBlue * w01 + p11.rgbBlue * w11;
    g = p00.rgbGreen * w00 + p10.rgbGreen * w10 + p01.rgbGreen * w01 + p11.rgbGreen * w11;
    r = p00.rgbRed * w00 + p10.rgbRed * w10 + p01.rgbRed * w01 + p11.rgbRed * w11;
    a = (p00.rgbReserved * w00 + p10.rgbReserved * w10 + p01.rgbReserved * w01 + p11.rgbReserved * w11) *
        (1.f / 255.f);
}

// High-quality area-averaging resample for premultiplied BGRA buffers.
vector<RGBQUAD> resampleArea(const RGBQUAD* src, int srcW, int srcH, int srcPitch, int dstW, int dstH) {
    vector<RGBQUAD> out(size_t(dstW) * dstH);
    float sx = float(srcW) / dstW;
    float sy = float(srcH) / dstH;
    for (int y = 0; y < dstH; ++y) {
        float y0 = y * sy, y1 = (y + 1) * sy;
        int iy0 = std::max(0, int(std::floor(y0)));
        int iy1 = std::min(srcH, int(std::ceil(y1)));
        for (int x = 0; x < dstW; ++x) {
            float x0 = x * sx, x1 = (x + 1) * sx;
            int ix0 = std::max(0, int(std::floor(x0)));
            int ix1 = std::min(srcW, int(std::ceil(x1)));
            float sr = 0, sg = 0, sb = 0, sa = 0, weight = 0;
            for (int py = iy0; py < iy1; ++py) {
                float wy = std::min(y1, float(py + 1)) - std::max(y0, float(py));
                auto row = src + size_t(py) * srcPitch;
                for (int px = ix0; px < ix1; ++px) {
                    float wx = std::min(x1, float(px + 1)) - std::max(x0, float(px));
                    float w = wx * wy;
                    const auto& p = row[px];
                    sb += p.rgbBlue * w;
                    sg += p.rgbGreen * w;
                    sr += p.rgbRed * w;
                    sa += p.rgbReserved * w;
                    weight += w;
                }
            }
            if (weight > 0.f) {
                float inv = 1.f / weight;
                out[size_t(y) * dstW + x] = {BYTE(std::clamp(sb * inv + 0.5f, 0.f, 255.f)),
                                             BYTE(std::clamp(sg * inv + 0.5f, 0.f, 255.f)),
                                             BYTE(std::clamp(sr * inv + 0.5f, 0.f, 255.f)),
                                             BYTE(std::clamp(sa * inv + 0.5f, 0.f, 255.f))};
            }
        }
    }
    return out;
}

// Separable box blur (2 passes approximates a Gaussian) for floating icon shadows.
vector<uint8_t> blurShadow(const vector<RGBQUAD>& pixels, int w, int h, int pad, int radius) {
    int sw = w + 2 * pad, sh = h + 2 * pad;
    vector<float> a(size_t(sw) * sh, 0.f), b(size_t(sw) * sh, 0.f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            a[size_t(y + pad) * sw + (x + pad)] = pixels[size_t(y) * w + x].rgbReserved;
    int r = std::max(1, radius);
    float inv = 1.f / float(2 * r + 1);
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < sh; ++y) {
            float sum = 0.f;
            for (int k = -r; k <= r; ++k)
                sum += a[size_t(y) * sw + std::clamp(k, 0, sw - 1)];
            for (int x = 0; x < sw; ++x) {
                b[size_t(y) * sw + x] = sum * inv;
                sum += a[size_t(y) * sw + std::min(x + r + 1, sw - 1)] -
                       a[size_t(y) * sw + std::max(x - r, 0)];
            }
        }
        for (int x = 0; x < sw; ++x) {
            float sum = 0.f;
            for (int k = -r; k <= r; ++k)
                sum += b[size_t(std::clamp(k, 0, sh - 1)) * sw + x];
            for (int y = 0; y < sh; ++y) {
                a[size_t(y) * sw + x] = sum * inv;
                sum += b[size_t(std::min(y + r + 1, sh - 1)) * sw + x] -
                       b[size_t(std::max(y - r, 0)) * sw + x];
            }
        }
    }
    vector<uint8_t> result(size_t(sw) * sh);
    for (size_t i = 0; i < a.size(); ++i)
        result[i] = uint8_t(std::clamp(a[i] + 0.5f, 0.f, 255.f));
    return result;
}

IWICImagingFactory* wicFactory() {
    static ComPtr<IWICImagingFactory> factory;
    if (!factory)
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    return factory.Get();
}

integration::Icon shellItemIcon(const fs::path& path, int side) {
    ComPtr<IShellItemImageFactory> factory;
    HBITMAP bmp{};
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->GetImage({side, side}, SIIGBF_ICONONLY, &bmp)))
        return {};
    BITMAP info{};
    GetObjectW(bmp, sizeof info, &info);
    auto mask = zeroMask(info.bmWidth, info.bmHeight);
    ICONINFO iconInfo{TRUE, 0, 0, mask, bmp};
    auto icon = std::make_shared<integration::Asset>();
    if (mask)
        icon->image = CreateIconIndirect(&iconInfo);
    icon->artwork = {info.bmWidth, info.bmHeight};
    DeleteObject(mask);
    DeleteObject(bmp);
    return icon->image ? icon : nullptr;
}

integration::Icon typeIcon(const wstring& name, DWORD attributes) {
    SHFILEINFOW info{};
    if (SHGetFileInfoW(name.c_str(), attributes, &info, sizeof info,
                       SHGFI_USEFILEATTRIBUTES | SHGFI_SYSICONINDEX)) {
        ComPtr<IImageList> list;
        HICON image{};
        if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_PPV_ARGS(&list))) &&
            SUCCEEDED(list->GetIcon(info.iIcon, ILD_TRANSPARENT, &image)) && image) {
            auto icon = std::make_shared<integration::Asset>();
            icon->image = image;
            return icon;
        }
    }
    if (!SHGetFileInfoW(name.c_str(), attributes, &info, sizeof info,
                        SHGFI_USEFILEATTRIBUTES | SHGFI_ICON | SHGFI_LARGEICON))
        return {};
    auto icon = std::make_shared<integration::Asset>();
    icon->image = info.hIcon;
    return icon;
}

// Middle-ellipsis preserving the file extension or "· 共 N 项" suffix.
std::pair<wstring, bool> fitMiddleEllipsis(HDC dc, const wstring& text, int maxWidth) {
    SIZE extent{};
    if (text.empty() || !GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &extent) ||
        extent.cx <= maxWidth)
        return {text, false};
    const wstring dots = L"\u2026";
    size_t len = text.size();
    size_t countSuffix = text.rfind(L" · ");
    size_t dot = text.rfind(L'.');
    size_t tailMin = (countSuffix != wstring::npos && countSuffix > 0 && len - countSuffix <= 22)
                         ? (len - countSuffix + 2)
                   : (dot != wstring::npos && dot > 0 && len - dot <= 8) ? (len - dot + 3)
                                                                         : 6;
    tailMin = std::min(tailMin, len / 2);
    size_t lo = 1, hi = len - 1;
    wstring best = dots;
    while (lo <= hi) {
        size_t keep = (lo + hi) / 2;
        size_t right = std::clamp(std::max(tailMin, keep * 2 / 5), size_t(1), keep);
        size_t left = keep - right;
        if (left == 0 && keep >= 2) {
            left = 1;
            right = keep - 1;
        }
        // Avoid splitting UTF-16 surrogate pairs.
        if (left > 0 && left < len && IS_LOW_SURROGATE(text[left]))
            --left;
        size_t rightStart = len - right;
        if (rightStart > 0 && rightStart < len && IS_LOW_SURROGATE(text[rightStart]))
            ++rightStart;
        wstring candidate = text.substr(0, left) + dots + text.substr(rightStart);
        GetTextExtentPoint32W(dc, candidate.c_str(), int(candidate.size()), &extent);
        if (extent.cx <= maxWidth) {
            best = std::move(candidate);
            lo = keep + 1;
        } else {
            if (keep == 1)
                break;
            hi = keep - 1;
        }
    }
    return {std::move(best), true};
}
} // namespace

struct FolderStack::Job {
    UINT_PTR generation{};
    std::atomic<bool> canceled{};
    std::mutex lock;
    vector<Entry> entries;
    int totalCount{};
    bool unreadable{};
};

void FolderStack::enumerate(std::shared_ptr<Job> job, fs::path folder, int limit, FolderSort sort,
                            HWND target) {
    struct File {
        wstring name;
        FILETIME modified;
        DWORD attributes;
    };
    double start = seconds();
    vector<File> selected;
    int totalCount = 0;
    auto lessName = [](const File& a, const File& b) {
        int order = CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE);
        return order == CSTR_EQUAL ? a.name < b.name : order == CSTR_LESS_THAN;
    };
    auto compare = [&](const File& a, const File& b) {
        if (sort == FolderSort::Name)
            return lessName(a, b);
        if (sort == FolderSort::FoldersFirst) {
            bool aDir = (a.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            bool bDir = (b.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (aDir != bDir)
                return aDir;
            return lessName(a, b);
        }
        int time = CompareFileTime(&a.modified, &b.modified);
        return time ? time > 0 : lessName(a, b);
    };

    WIN32_FIND_DATAW data{};
    auto find = FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                 nullptr, 0);
    DWORD error = find == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    bool inaccessible =
        error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND && error != ERROR_NO_MORE_FILES;
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (job->canceled)
                break;
            if ((data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) ||
                !wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L".."))
                continue;
            ++totalCount;
            File file{data.cFileName, data.ftLastWriteTime, data.dwFileAttributes};
            auto before = std::lower_bound(selected.begin(), selected.end(), file, compare);
            if (int(selected.size()) < limit || before != selected.end()) {
                selected.insert(before, std::move(file));
                if (int(selected.size()) > limit)
                    selected.pop_back();
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    if (job->canceled)
        return;
    auto com = OleInitialize(nullptr);
    vector<Entry> entries;
    entries.reserve(selected.size());
    for (auto& file : selected) {
        bool dir = (file.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        entries.push_back({file.name, {}, false, dir});
    }
    // Keep fast directories within the ~50ms reveal buffer so thumbnails arrive in one shot.
    bool posted = false;
    auto publish = [&] {
        {
            std::lock_guard lock(job->lock);
            job->entries = entries;
            job->totalCount = totalCount;
            job->unreadable = inaccessible;
        }
        posted = true;
        PostMessageW(target, ready, job->generation, 0);
    };
    if (SUCCEEDED(com)) {
        int dirty = 0;
        double lastPost = start;
        for (size_t i = 0; i < selected.size() && !job->canceled; ++i) {
            auto fullPath = folder / selected[i].name;
            bool dir = entries[i].directory;
            integration::Icon image;
            bool thumb = false;
            if (!dir) {
                image = integration::fileThumbnail(fullPath);
                thumb = image != nullptr;
            }
            if (!image)
                image = shellItemIcon(fullPath, 128);
            if (!image)
                image = typeIcon(selected[i].name, selected[i].attributes);
            entries[i].icon = std::move(image);
            entries[i].thumbnail = thumb;
            if (posted) {
                {
                    std::lock_guard lock(job->lock);
                    if (i < job->entries.size()) {
                        job->entries[i].icon = entries[i].icon;
                        job->entries[i].thumbnail = entries[i].thumbnail;
                    }
                }
                ++dirty;
                double now = seconds();
                if (dirty >= 4 || now - lastPost >= 0.045 || i + 1 == selected.size()) {
                    dirty = 0;
                    lastPost = now;
                    PostMessageW(target, ready, job->generation, 1);
                }
            } else if (seconds() - start >= 0.038) {
                for (size_t j = i + 1; j < selected.size(); ++j)
                    entries[j].icon = typeIcon(selected[j].name, selected[j].attributes);
                publish();
                lastPost = seconds();
            }
        }
        if (posted && dirty > 0 && !job->canceled)
            PostMessageW(target, ready, job->generation, 1);
        OleUninitialize();
    } else {
        for (size_t i = 0; i < selected.size(); ++i)
            entries[i].icon = typeIcon(selected[i].name, selected[i].attributes);
    }
    if (!job->canceled && !posted)
        publish();
}

void FolderStack::prepareText(Cell& cell, const wstring& text, int maxWidth) {
    auto oldFont = SelectObject(dc, font);
    auto [fitted, truncated] = fitMiddleEllipsis(dc, text, maxWidth);
    SIZE extent{};
    GetTextExtentPoint32W(dc, fitted.c_str(), int(fitted.size()), &extent);
    SelectObject(dc, oldFont);

    int textW = std::max(1, int(extent.cx) + px(4));
    int textH = std::max(1, int(extent.cy) + px(2));
    int w2 = textW * 2, h2 = textH * 2;
    TextMask mask;
    mask.width = w2;
    mask.height = h2;
    mask.display = fitted;
    mask.truncated = truncated;
    mask.alpha.assign(size_t(w2) * h2, 0);

    HDC scratch = CreateCompatibleDC(nullptr);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), w2, -h2, 1, 32, BI_RGB}};
    void* raw = nullptr;
    HBITMAP dib = CreateDIBSection(scratch, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
    if (scratch && dib) {
        auto prevBmp = SelectObject(scratch, dib);
        auto prevFont = SelectObject(scratch, font2x);
        PatBlt(scratch, 0, 0, w2, h2, BLACKNESS);
        SetBkMode(scratch, TRANSPARENT);
        SetTextColor(scratch, RGB(255, 255, 255));
        RECT r{0, 0, w2, h2};
        DrawTextW(scratch, fitted.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        GdiFlush();
        auto* src = static_cast<const RGBQUAD*>(raw);
        for (int i = 0; i < w2 * h2; ++i)
            mask.alpha[i] = src[i].rgbRed;
        SelectObject(scratch, prevFont);
        SelectObject(scratch, prevBmp);
    }
    if (dib)
        DeleteObject(dib);
    if (scratch)
        DeleteDC(scratch);
    cell.caption = std::move(mask);
}

void FolderStack::bakeCapsule(Cell& cell) const {
    float halfW = cell.capW * 0.5f;
    float halfH = cell.capH * 0.5f;
    float radius = std::min(halfH, 9.5f * dpi);
    float shadowRad = 4.2f * dpi;
    float shadowOffY = 2.0f * dpi;
    int pad = std::max(4, int(std::ceil(14.f * dpi)));
    int extraBottom = int(std::ceil(shadowOffY));
    int w = int(std::ceil(cell.capW)) + 2 * pad;
    int h = int(std::ceil(cell.capH)) + 2 * pad + extraBottom;

    CachedSprite sprite;
    sprite.width = w;
    sprite.height = h;
    sprite.centerX = w * 0.5f;
    sprite.centerY = pad + halfH;
    sprite.normal.resize(size_t(w) * h);
    sprite.hovered.resize(size_t(w) * h);

    bool dark = darkMode;
    float base0 = dark ? 35.f : 249.f, base1 = dark ? 58.f : 255.f;
    float rim0 = dark ? 47.f : -36.f, rim1 = dark ? 84.f : -60.f;
    float ink0 = dark ? 248.f : 27.f, ink1 = dark ? 255.f : 12.f;
    float alpha0 = dark ? 0.91f : 0.92f, alpha1 = dark ? 0.97f : 0.98f;
    float sh0 = dark ? 0.23f : 0.15f, sh1 = sh0 * 1.22f;

    int tw = cell.caption.width, th = cell.caption.height;
    float textHalfW = tw * 0.25f, textHalfH = th * 0.25f;

    for (int y = 0; y < h; ++y) {
        float ly = y + 0.5f - sprite.centerY;
        float sly = ly - shadowOffY;
        for (int x = 0; x < w; ++x) {
            float lx = x + 0.5f - sprite.centerX;
            float d = sdRoundBox(lx, ly, halfW, halfH, radius);
            if (d > pad)
                continue;
            float cover = std::clamp(0.5f - d, 0.f, 1.f);
            float shFactor = 0.f;
            if (cover < 1.f) {
                float sd = sdRoundBox(lx, sly, halfW, halfH, radius);
                float falloff = std::max(0.f, sd) / shadowRad;
                if (falloff < 3.4f) {
                    float ny = std::clamp((sly + halfH) / (2.f * halfH), 0.f, 1.f);
                    shFactor = (0.65f + 0.35f * ny) * std::exp(-0.5f * falloff * falloff);
                }
            }
            if (cover <= 0.f && shFactor <= 0.002f)
                continue;
            float ink = 0.f;
            if (cover > 0.f && tw > 0 && th > 0 && std::fabs(lx) <= textHalfW + 1.f &&
                std::fabs(ly) <= textHalfH + 1.f) {
                float u = (lx + textHalfW) * 2.f - 0.5f;
                float v = (ly + textHalfH) * 2.f - 0.5f;
                ink = sampleMaskBilinear(cell.caption.alpha, tw, th, u, v);
            }
            float rim = std::clamp(d + 1.45f, 0.f, 1.f);
            size_t idx = size_t(y) * w + x;

            float fill0 = cover * (alpha0 + (1.f - alpha0) * ink);
            float outA0 = std::clamp(fill0 + sh0 * shFactor * (1.f - cover), 0.f, 1.f);
            float val0 = fill0 * std::lerp(base0 + rim * rim0, ink0, ink);
            sprite.normal[idx] = makePremul(val0, val0, val0, outA0);

            float fill1 = cover * (alpha1 + (1.f - alpha1) * ink);
            float outA1 = std::clamp(fill1 + sh1 * shFactor * (1.f - cover), 0.f, 1.f);
            float val1 = fill1 * std::lerp(base1 + rim * rim1, ink1, ink);
            sprite.hovered[idx] = makePremul(val1, val1, val1, outA1);
        }
    }
    cell.capSprite = std::move(sprite);
}

// Unified integrated "Open folder" action capsule with thin-line SDF folder+arrow icon and distinct tint.
void FolderStack::bakeActionCapsule() {
    if (!hasAction) {
        explorer.capSprite = {};
        return;
    }
    float halfW = explorer.capW * 0.5f;
    float halfH = explorer.capH * 0.5f;
    float radius = std::min(halfH, 11.f * dpi);
    float shadowRad = 4.6f * dpi;
    float shadowOffY = 2.2f * dpi;
    int pad = std::max(4, int(std::ceil(15.f * dpi)));
    int extraBottom = int(std::ceil(shadowOffY));
    int w = int(std::ceil(explorer.capW)) + 2 * pad;
    int h = int(std::ceil(explorer.capH)) + 2 * pad + extraBottom;

    CachedSprite sprite;
    sprite.width = w;
    sprite.height = h;
    sprite.centerX = w * 0.5f;
    sprite.centerY = pad + halfH;
    sprite.normal.resize(size_t(w) * h);
    sprite.hovered.resize(size_t(w) * h);

    bool dark = darkMode;
    float iconHalf = 7.5f * dpi;
    float iconGap = 7.f * dpi;
    int tw = explorer.caption.width, th = explorer.caption.height;
    float textW = tw * 0.5f, textHalfW = tw * 0.25f, textHalfH = th * 0.25f;
    float contentW = iconHalf * 2.f + iconGap + textW;
    float contentLeft = -contentW * 0.5f;
    float iconCenterX = contentLeft + iconHalf;
    float textCenterX = contentLeft + iconHalf * 2.f + iconGap + textHalfW;

    // Cohesive translucent frosted neutral pill matching dock hover labels (dock/label.h).
    float bgR0 = dark ? 34.f : 249.f, bgG0 = dark ? 34.f : 249.f, bgB0 = dark ? 36.f : 251.f;
    float bgR1 = dark ? 54.f : 255.f, bgG1 = dark ? 54.f : 255.f, bgB1 = dark ? 58.f : 255.f;
    float rimR0 = dark ? 78.f : 213.f, rimG0 = dark ? 80.f : 215.f, rimB0 = dark ? 84.f : 219.f;
    float rimR1 = dark ? 132.f : 182.f, rimG1 = dark ? 136.f : 186.f, rimB1 = dark ? 142.f : 194.f;
    float icR0 = dark ? 226.f : 56.f, icG0 = dark ? 228.f : 58.f, icB0 = dark ? 232.f : 64.f;
    float icR1 = dark ? 255.f : 18.f, icG1 = dark ? 255.f : 20.f, icB1 = dark ? 255.f : 26.f;
    float txR0 = dark ? 246.f : 28.f, txG0 = dark ? 246.f : 28.f, txB0 = dark ? 248.f : 30.f;
    float txR1 = dark ? 255.f : 12.f, txG1 = dark ? 255.f : 12.f, txB1 = dark ? 255.f : 14.f;
    float alpha0 = dark ? 0.84f : 0.88f, alpha1 = dark ? 0.94f : 0.96f;
    float sh0 = dark ? 0.22f : 0.14f, sh1 = sh0 * 1.24f;

    for (int y = 0; y < h; ++y) {
        float ly = y + 0.5f - sprite.centerY;
        float sly = ly - shadowOffY;
        for (int x = 0; x < w; ++x) {
            float lx = x + 0.5f - sprite.centerX;
            float d = sdRoundBox(lx, ly, halfW, halfH, radius);
            if (d > pad)
                continue;
            float cover = std::clamp(0.5f - d, 0.f, 1.f);
            float shFactor = 0.f;
            if (cover < 1.f) {
                float sd = sdRoundBox(lx, sly, halfW, halfH, radius);
                float falloff = std::max(0.f, sd) / shadowRad;
                if (falloff < 3.4f) {
                    float ny = std::clamp((sly + halfH) / (2.f * halfH), 0.f, 1.f);
                    shFactor = (0.65f + 0.35f * ny) * std::exp(-0.5f * falloff * falloff);
                }
            }
            if (cover <= 0.f && shFactor <= 0.002f)
                continue;

            float glyph = 0.f;
            if (cover > 0.f && std::fabs(lx - iconCenterX) <= iconHalf + 2.f &&
                std::fabs(ly) <= iconHalf + 2.f) {
                float id = sdFolderOpenIcon((lx - iconCenterX) / iconHalf, ly / iconHalf) * iconHalf;
                glyph = std::clamp(0.5f - id, 0.f, 1.f);
            }
            float ink = 0.f;
            float tx = lx - textCenterX;
            if (cover > 0.f && tw > 0 && th > 0 && std::fabs(tx) <= textHalfW + 1.f &&
                std::fabs(ly) <= textHalfH + 1.f) {
                float u = (tx + textHalfW) * 2.f - 0.5f;
                float v = (ly + textHalfH) * 2.f - 0.5f;
                ink = sampleMaskBilinear(explorer.caption.alpha, tw, th, u, v);
            }
            float rim = std::clamp(d + 1.45f, 0.f, 1.f);
            float sheen = std::clamp(-ly / halfH, 0.f, 1.f) * (dark ? 5.f : 3.f);
            float fgMax = std::max(ink, glyph);
            size_t idx = size_t(y) * w + x;

            auto compose = [&](float bgR, float bgG, float bgB, float rR, float rG, float rB, float iR,
                               float iG, float iB, float tR, float tG, float tB, float baseA, float shA) {
                float pr = std::lerp(std::min(255.f, bgR + sheen), rR, rim);
                float pg = std::lerp(std::min(255.f, bgG + sheen), rG, rim);
                float pb = std::lerp(std::min(255.f, bgB + sheen), rB, rim);
                pr = std::lerp(pr, iR, glyph);
                pg = std::lerp(pg, iG, glyph);
                pb = std::lerp(pb, iB, glyph);
                pr = std::lerp(pr, tR, ink);
                pg = std::lerp(pg, tG, ink);
                pb = std::lerp(pb, tB, ink);
                float fill = cover * (baseA + (1.f - baseA) * fgMax);
                float outA = std::clamp(fill + shA * shFactor * (1.f - cover), 0.f, 1.f);
                return makePremul(pr * fill, pg * fill, pb * fill, outA);
            };
            sprite.normal[idx] =
                compose(bgR0, bgG0, bgB0, rimR0, rimG0, rimB0, icR0, icG0, icB0, txR0, txG0, txB0, alpha0, sh0);
            sprite.hovered[idx] =
                compose(bgR1, bgG1, bgB1, rimR1, rimG1, rimB1, icR1, icG1, icB1, txR1, txG1, txB1, alpha1, sh1);
        }
    }
    explorer.capSprite = std::move(sprite);
}

void FolderStack::bakeArtwork(Cell& cell) const {
    const auto& art = cell.artwork;
    if (!art.width || !art.height || art.pixels.empty()) {
        cell.picSprite = {};
        return;
    }
    bool dark = darkMode;
    float halfW = art.width * 0.5f;
    float halfH = art.height * 0.5f;
    float shadowOffY = 2.6f * dpi;
    int extraBottom = int(std::ceil(shadowOffY));

    if (art.card) {
        float radius = std::min({9.5f * dpi, halfW * 0.28f, halfH * 0.28f});
        float shadowRad = 5.2f * dpi;
        int pad = std::max(4, int(std::ceil(16.f * dpi)));
        int w = art.width + 2 * pad;
        int h = art.height + 2 * pad + extraBottom;

        CachedSprite sprite;
        sprite.width = w;
        sprite.height = h;
        sprite.centerX = w * 0.5f;
        sprite.centerY = pad + halfH;
        sprite.normal.resize(size_t(w) * h);
        sprite.hovered.resize(size_t(w) * h);

        float sh0 = dark ? 0.30f : 0.20f, sh1 = sh0 * 1.18f;
        float rimA0 = dark ? 0.20f : 0.11f, rimA1 = dark ? 0.38f : 0.19f;
        float rimTone = dark ? 255.f : 0.f;
        float bg = dark ? 245.f : 255.f;

        for (int y = 0; y < h; ++y) {
            float ly = y + 0.5f - sprite.centerY;
            float sly = ly - shadowOffY;
            for (int x = 0; x < w; ++x) {
                float lx = x + 0.5f - sprite.centerX;
                float d = sdRoundBox(lx, ly, halfW, halfH, radius);
                if (d > pad)
                    continue;
                float cover = std::clamp(0.5f - d, 0.f, 1.f);
                float shFactor = 0.f;
                if (cover < 1.f) {
                    float sd = sdRoundBox(lx, sly, halfW, halfH, radius);
                    float falloff = std::max(0.f, sd) / shadowRad;
                    if (falloff < 3.4f) {
                        float ny = std::clamp((sly + halfH) / (2.f * halfH), 0.f, 1.f);
                        shFactor = (0.65f + 0.35f * ny) * std::exp(-0.5f * falloff * falloff);
                    }
                }
                if (cover <= 0.f && shFactor <= 0.002f)
                    continue;
                size_t idx = size_t(y) * w + x;
                if (cover <= 0.f) {
                    sprite.normal[idx] = makePremul(0.f, 0.f, 0.f, sh0 * shFactor);
                    sprite.hovered[idx] = makePremul(0.f, 0.f, 0.f, sh1 * shFactor);
                    continue;
                }
                float u = lx + halfW - 0.5f;
                float v = ly + halfH - 0.5f;
                float sr, sg, sb, sa;
                sampleBgraBilinear(art.pixels, art.width, art.height, u, v, true, sr, sg, sb, sa);
                float invSa = 1.f - sa;
                float cr0 = sr + bg * invSa, cg0 = sg + bg * invSa, cb0 = sb + bg * invSa;
                float cr1 = std::min(255.f, cr0 + 12.f);
                float cg1 = std::min(255.f, cg0 + 12.f);
                float cb1 = std::min(255.f, cb0 + 12.f);
                float rimBand = std::clamp(d + 1.15f, 0.f, 1.f);
                float r0 = std::lerp(cr0, rimTone, rimBand * rimA0) * cover;
                float g0 = std::lerp(cg0, rimTone, rimBand * rimA0) * cover;
                float b0 = std::lerp(cb0, rimTone, rimBand * rimA0) * cover;
                float r1 = std::lerp(cr1, rimTone, rimBand * rimA1) * cover;
                float g1 = std::lerp(cg1, rimTone, rimBand * rimA1) * cover;
                float b1 = std::lerp(cb1, rimTone, rimBand * rimA1) * cover;
                float outA0 = std::clamp(cover + sh0 * shFactor * (1.f - cover), 0.f, 1.f);
                float outA1 = std::clamp(cover + sh1 * shFactor * (1.f - cover), 0.f, 1.f);
                sprite.normal[idx] = makePremul(r0, g0, b0, outA0);
                sprite.hovered[idx] = makePremul(r1, g1, b1, outA1);
            }
        }
        cell.picSprite = std::move(sprite);
        return;
    }

    // Floating transparent icon: bake silhouette shadow + premultiplied artwork once.
    int pad = art.shadowPad + 2;
    int sw = art.width + 2 * art.shadowPad;
    int sh = art.height + 2 * art.shadowPad;
    int w = art.width + 2 * pad;
    int h = art.height + 2 * pad + extraBottom;

    CachedSprite sprite;
    sprite.width = w;
    sprite.height = h;
    sprite.centerX = w * 0.5f;
    sprite.centerY = pad + halfH;
    sprite.normal.resize(size_t(w) * h);
    sprite.hovered.resize(size_t(w) * h);

    float sh0 = dark ? 0.25f : 0.16f, sh1 = sh0 * 1.20f;
    for (int y = 0; y < h; ++y) {
        float ly = y + 0.5f - sprite.centerY;
        float sly = ly - shadowOffY;
        for (int x = 0; x < w; ++x) {
            float lx = x + 0.5f - sprite.centerX;
            size_t idx = size_t(y) * w + x;
            RGBQUAD px0{}, px1{};
            if (!art.shadow.empty()) {
                float su = lx + sw * 0.5f - 0.5f;
                float sv = sly + sh * 0.5f - 0.5f;
                float sMask = sampleMaskBilinear(art.shadow, sw, sh, su, sv);
                if (sMask > 0.002f) {
                    px0 = makePremul(0.f, 0.f, 0.f, sMask * sh0);
                    px1 = makePremul(0.f, 0.f, 0.f, sMask * sh1);
                }
            }
            float u = lx + halfW - 0.5f;
            float v = ly + halfH - 0.5f;
            float sr, sg, sb, sa;
            sampleBgraBilinear(art.pixels, art.width, art.height, u, v, false, sr, sg, sb, sa);
            if (sa > 0.002f) {
                blendOver(px0, sr, sg, sb, sa);
                float lift = 18.f * sa;
                blendOver(px1, std::min(255.f * sa, sr + lift), std::min(255.f * sa, sg + lift),
                          std::min(255.f * sa, sb + lift), sa);
            }
            sprite.normal[idx] = px0;
            sprite.hovered[idx] = px1;
        }
    }
    cell.picSprite = std::move(sprite);
}

void FolderStack::rebakeSprites() {
    for (auto& cell : cells) {
        bakeCapsule(cell);
        if (!entries.empty())
            bakeArtwork(cell);
    }
    bakeActionCapsule();
}

void FolderStack::syncArtwork() {
    auto* factory = wicFactory();
    if (!factory)
        return;
    int targetMax = std::max(px(40), artworkMaxPx);
    int shadowPad = px(10);
    int shadowRadius = std::max(2, px(4));
    for (size_t i = 0; i < entries.size() && i < cells.size(); ++i) {
        auto& entry = entries[i];
        auto& cell = cells[i];
        if (!entry.icon || !entry.icon->image) {
            cell.artwork = {};
            cell.picSprite = {};
            cell.decodedIcon = nullptr;
            continue;
        }
        if (cell.decodedIcon == entry.icon.get() && cell.decodedThumbnail == entry.thumbnail &&
            cell.decodedDirectory == entry.directory)
            continue;
        cell.decodedIcon = entry.icon.get();
        cell.decodedThumbnail = entry.thumbnail;
        cell.decodedDirectory = entry.directory;
        cell.artwork = {};
        cell.picSprite = {};

        ComPtr<IWICBitmap> wicBmp;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(factory->CreateBitmapFromHICON(entry.icon->image, &wicBmp)) ||
            FAILED(factory->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(wicBmp.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                         nullptr, 0, WICBitmapPaletteTypeCustom)))
            continue;
        UINT srcW = 0, srcH = 0;
        if (FAILED(converter->GetSize(&srcW, &srcH)) || !srcW || !srcH)
            continue;
        vector<RGBQUAD> raw(size_t(srcW) * srcH);
        if (FAILED(converter->CopyPixels(nullptr, srcW * 4, UINT(raw.size() * 4),
                                         reinterpret_cast<BYTE*>(raw.data()))))
            continue;

        // Trim transparent outer margins so icons and thumbnails fill their slot crisply.
        int minX = int(srcW), minY = int(srcH), maxX = -1, maxY = -1;
        for (int y = 0; y < int(srcH); ++y) {
            auto row = raw.data() + size_t(y) * srcW;
            for (int x = 0; x < int(srcW); ++x) {
                if (row[x].rgbReserved > 4) {
                    minX = std::min(minX, x);
                    minY = std::min(minY, y);
                    maxX = std::max(maxX, x);
                    maxY = std::max(maxY, y);
                }
            }
        }
        if (maxX < minX || maxY < minY)
            continue;
        int cropW = maxX - minX + 1, cropH = maxY - minY + 1;
        const RGBQUAD* cropPtr = raw.data() + size_t(minY) * srcW + minX;

        bool isCard = false;
        if (entry.thumbnail && !entry.directory && cropW >= 8 && cropH >= 8) {
            auto alphaAt = [&](int x, int y) { return cropPtr[size_t(y) * srcW + x].rgbReserved; };
            int insetX = std::min(2, cropW / 8);
            int insetY = std::min(2, cropH / 8);
            isCard = alphaAt(insetX, insetY) >= 200 && alphaAt(cropW - 1 - insetX, insetY) >= 200 &&
                     alphaAt(insetX, cropH - 1 - insetY) >= 200 &&
                     alphaAt(cropW - 1 - insetX, cropH - 1 - insetY) >= 200;
        }

        int dstW = targetMax, dstH = targetMax;
        if (cropW >= cropH)
            dstH = std::max(px(28), int(std::round(float(targetMax) * cropH / cropW)));
        else
            dstW = std::max(px(28), int(std::round(float(targetMax) * cropW / cropH)));

        SpriteBitmap art;
        art.width = dstW;
        art.height = dstH;
        art.card = isCard;
        art.pixels = resampleArea(cropPtr, cropW, cropH, int(srcW), dstW, dstH);
        if (!isCard) {
            art.shadowPad = shadowPad;
            art.shadow = blurShadow(art.pixels, dstW, dstH, shadowPad, shadowRadius);
        }
        cell.artwork = std::move(art);
        cell.picW = float(dstW);
        cell.picH = float(dstH);
        bakeArtwork(cell);
    }
}

bool FolderStack::arrange() {
    int margin = px(12);
    int gap = px(11);
    int width = work.right - work.left;
    int height = work.bottom - work.top;
    int center = vertical() ? (anchor.top + anchor.bottom) / 2 : (anchor.left + anchor.right) / 2;
    int start = (side == 0 ? anchor.top : side == 1 ? anchor.bottom : side == 2 ? anchor.right : anchor.left);
    int count = std::max(1, int(entries.size()));
    hasAction = opts.action != FolderAction::Hidden;
    bool actionBottom = opts.action == FolderAction::Bottom;

    wstring folderName = folderDisplayName(folder);
    bool hasOverflow = !loading && totalCount > int(entries.size());
    explorerFullCaption = folderName.empty() ? wstring(i18n::tr(L"打开文件夹"))
                                             : i18n::fmt(L"打开「{0}」", {folderName});
    if (hasOverflow)
        explorerFullCaption += i18n::fmt(L" · 共 {0} 项", {std::to_wstring(totalCount)});

    int actionH = px(30);
    int actionIconArea = px(15) + px(7);
    int actionPadX = px(25);
    int maxActionLabel = vertical() ? std::min(px(236), width - 2 * margin - px(16))
                                    : std::min(px(276), width - 2 * margin - px(16));
    maxActionLabel = std::max(maxActionLabel, px(128));

    explorer = {};
    int actionW = 0;
    if (hasAction) {
        prepareText(explorer, explorerFullCaption, maxActionLabel - actionPadX - actionIconArea);
        int textVisualW = (explorer.caption.width + 1) / 2;
        actionW = std::clamp(textVisualW + actionPadX + actionIconArea, px(108), maxActionLabel);
        explorer.capW = float(actionW);
        explorer.capH = float(actionH);
    }

    gridActive = opts.grid && int(entries.size()) >= 2;
    cells.clear();
    RECT bounds{};

    if (gridActive) {
        // Beta: high-capacity multi-column quick file browser with position-aware
        // bilateral expansion and Explorer-style top-to-bottom reading order.
        int thumb = px(56);
        artworkMaxPx = thumb;
        int capH = px(22);
        int maxCapW = px(102);
        int textPadX = px(8);
        int colStride = px(112);
        int rowStride = px(88);

        if (!vertical()) {
            int room = side == 0 ? anchor.top - work.top : work.bottom - anchor.bottom;
            float actionFootprint = hasAction && actionBottom ? float(actionH + px(14)) : 0.f;
            float topActionFootprint = hasAction && !actionBottom ? float(actionH + px(14)) : 0.f;
            int maxColsByWidth = std::clamp((width - 2 * margin - px(24)) / colStride, 1, 5);
            int maxRowsByRoom =
                std::max(1, int((room - margin - actionFootprint - topActionFootprint - px(20)) / rowStride));
            int targetRows = std::clamp(opts.limit, 1, maxRowsByRoom);
            int reqCols = std::clamp(opts.gridCols, 2, 5);
            if (count <= targetRows) {
                gridCols = 1;
                gridRows = count;
            } else {
                int neededByTarget = (count + targetRows - 1) / targetRows;
                int neededByRoom = (count + maxRowsByRoom - 1) / maxRowsByRoom;
                int capCols = std::min(maxColsByWidth, count);
                int desiredCols = std::max(neededByRoom, std::min(reqCols, neededByTarget));
                gridCols = std::clamp(desiredCols, 1, capCols);
                gridRows = (count + gridCols - 1) / gridCols;
            }

            float gridSpanW = float((gridCols - 1) * colStride + maxCapW);
            float relX = width > 0 ? float(center - work.left) / float(width) : 0.5f;
            enum class ExpandMode { Right, Center, Left };
            ExpandMode expandMode =
                relX < 0.28f ? ExpandMode::Right : (relX > 0.72f ? ExpandMode::Left : ExpandMode::Center);

            float desiredLeftCol = expandMode == ExpandMode::Left
                                       ? (float(center) - float(gridCols - 1) * colStride)
                                   : expandMode == ExpandMode::Right
                                       ? float(center)
                                       : (float(center) - float(gridCols - 1) * colStride * 0.5f);
            float minLeftCol = float(work.left + margin) + maxCapW * 0.5f + px(6);
            float maxLeftCol =
                std::max(minLeftCol, float(work.right - margin) - gridSpanW + maxCapW * 0.5f - px(6));
            float leftColX = std::clamp(desiredLeftCol, minLeftCol, maxLeftCol);

            int curveDirection = expandMode == ExpandMode::Left ? 1 : -1;
            float maxSweep = 0.f;
            if (expandMode == ExpandMode::Center) {
                float availLeft = std::max(0.f, leftColX - minLeftCol);
                float availRight = std::max(0.f, maxLeftCol - leftColX);
                maxSweep = std::min(float(px(26)), std::min(availLeft, availRight));
            } else {
                float availSweep = curveDirection > 0 ? (maxLeftCol - leftColX) : (leftColX - minLeftCol);
                maxSweep = std::min(float(px(36)), std::max(0.f, availSweep));
            }

            float firstRowDist = float(gap) + actionFootprint + thumb * 0.5f + px(6);
            if (side == 0)
                firstRowDist += float(capH + px(8));
            float tiltSign = side == 0 ? 1.f : -1.f;
            float anchorColF = expandMode == ExpandMode::Center ? float(gridCols - 1) * 0.5f
                                                                : (expandMode == ExpandMode::Left ? float(gridCols - 1) : 0.f);

            for (int i = 0; i < count; ++i) {
                int visualCol = 0, visualRow = 0, distRow = 0;
                if (opts.gridTopDown) {
                    visualCol = i / gridRows;
                    visualRow = i % gridRows;
                    distRow = (side == 0) ? (gridRows - 1 - visualRow) : visualRow;
                } else {
                    distRow = i / gridCols;
                    visualCol = i % gridCols;
                    visualRow = (side == 0) ? (gridRows - 1 - distRow) : distRow;
                }
                float rowT = gridRows > 1 ? float(distRow) / (gridRows - 1) : 0.f;

                Cell cell;
                cell.gridC = visualCol;
                cell.gridR = visualRow;
                prepareText(cell, entries[i].name, maxCapW - 2 * textPadX);
                int textVisualW = (cell.caption.width + 1) / 2;
                int capW = std::clamp(textVisualW + 2 * textPadX, px(44), maxCapW);

                float sweepX = 0.f;
                if (expandMode == ExpandMode::Center) {
                    float colNorm = gridCols > 1 ? (float(visualCol) / float(gridCols - 1)) * 2.f - 1.f : 0.f;
                    sweepX = colNorm * maxSweep * std::pow(rowT, 1.45f);
                    float tiltDeg = (0.4f + 3.4f * std::pow(rowT, 1.05f)) * colNorm;
                    cell.angle = tiltDeg * degToRad * tiltSign;
                } else {
                    sweepX = curveDirection * maxSweep * std::pow(rowT, 1.50f);
                    float tiltDeg = 0.5f + 4.0f * std::pow(rowT, 1.05f);
                    cell.angle = curveDirection * tiltDeg * degToRad * tiltSign;
                }

                float along = start + inward() * (firstRowDist + distRow * rowStride);
                cell.picX = leftColX + visualCol * colStride + sweepX;
                cell.picY = along;
                cell.picW = float(thumb);
                cell.picH = float(thumb);
                float capOffset = thumb * 0.5f + px(5) + capH * 0.5f;
                cell.capX = cell.picX - std::sin(cell.angle) * capOffset;
                cell.capY = cell.picY + std::cos(cell.angle) * capOffset;
                cell.capW = float(capW);
                cell.capH = float(capH);
                float colDist = std::abs(float(visualCol) - anchorColF);
                cell.drawLayer = distRow * 8 + int(std::round(colDist * 2.f));
                cell.delay = (actionBottom && hasAction ? 0.015 : 0.0) + distRow * 0.015 + colDist * 0.010;

                include(bounds, rotatedBounds(cell.picX, cell.picY, cell.picW, cell.picH, cell.angle));
                include(bounds, rotatedBounds(cell.capX, cell.capY, cell.capW, cell.capH, cell.angle));
                cells.push_back(std::move(cell));
            }
            if (hasAction) {
                float actRowT = actionBottom ? 0.f : 1.f;
                float actDist = actionBottom
                                    ? float(gap + actionH * 0.5f)
                                    : (firstRowDist + (gridRows - 1) * rowStride + thumb * 0.5f +
                                       (side == 1 ? capH + px(18) : px(16)) + actionH * 0.5f);
                float cx = 0.f;
                if (expandMode == ExpandMode::Center) {
                    explorer.angle = 0.f;
                    cx = leftColX + float(gridCols - 1) * colStride * 0.5f;
                } else {
                    float sweepX = curveDirection * maxSweep * std::pow(actRowT, 1.50f);
                    explorer.angle = curveDirection * (actionBottom ? 0.4f : 3.8f) * degToRad * tiltSign;
                    float anchorColX = leftColX + (expandMode == ExpandMode::Left ? (gridCols - 1) * colStride : 0.f);
                    float sideSign = expandMode == ExpandMode::Left ? -1.f : 1.f;
                    cx = anchorColX + sideSign * std::max(0.f, actionW * 0.5f - thumb * 0.5f) + sweepX;
                }
                explorer.capX = std::clamp(cx, float(work.left + margin + actionW * 0.5f),
                                           std::max(float(work.left + margin + actionW * 0.5f),
                                                    float(work.right - margin - actionW * 0.5f)));
                explorer.capY = start + inward() * actDist;
                explorer.delay = actionBottom ? 0.0 : (gridRows * 0.015 + 0.015);
                include(bounds, rotatedBounds(explorer.capX, explorer.capY, explorer.capW, explorer.capH,
                                              explorer.angle));
            }
        } else {
            // Vertical dock (left/right): high-capacity multi-column grid with top/center/bottom expansion.
            int laneStride = px(92);
            int actionReserveY = hasAction ? (actionH + px(14)) : 0;
            float topReserve = hasAction && !actionBottom ? float(actionReserveY) : 0.f;
            float bottomReserve = hasAction && actionBottom ? float(actionReserveY) : 0.f;
            int room = side == 2 ? work.right - anchor.right : anchor.left - work.left;
            int maxLanesByHeight = std::clamp((height - 2 * margin - actionReserveY - px(20)) / laneStride, 1, 5);
            int maxColsByRoom = std::max(1, (room - margin - px(20)) / colStride);
            int targetLanes = std::clamp(opts.limit, 1, maxLanesByHeight);
            int reqCols = std::clamp(opts.gridCols, 2, 5);
            if (count <= targetLanes) {
                gridCols = 1;
                gridRows = count;
            } else {
                int neededByTarget = (count + targetLanes - 1) / targetLanes;
                int neededByHeight = (count + maxLanesByHeight - 1) / maxLanesByHeight;
                int capCols = std::min(maxColsByRoom, count);
                int desiredCols = std::max(neededByHeight, std::min(reqCols, neededByTarget));
                gridCols = std::clamp(desiredCols, 1, capCols);
                gridRows = (count + gridCols - 1) / gridCols;
            }

            float gridSpanH = float((gridRows - 1) * laneStride + thumb + capH + px(12));
            float relY = height > 0 ? float(center - work.top) / float(height) : 0.5f;
            enum class ExpandMode { Down, Center, Up };
            ExpandMode expandMode =
                relY < 0.28f ? ExpandMode::Down : (relY > 0.72f ? ExpandMode::Up : ExpandMode::Center);

            float minTopLane = float(work.top + margin) + topReserve + thumb * 0.5f + px(4);
            float maxTopLane = std::max(minTopLane, float(work.bottom - margin) - bottomReserve - gridSpanH +
                                                        thumb * 0.5f + px(4));
            float desiredTopLane = expandMode == ExpandMode::Up
                                       ? (float(center) - float(gridRows - 1) * laneStride)
                                   : expandMode == ExpandMode::Down
                                       ? float(center)
                                       : (float(center) - float(gridRows - 1) * laneStride * 0.5f);
            float topLaneY = std::clamp(desiredTopLane, minTopLane, maxTopLane);

            int curveDirection = expandMode == ExpandMode::Up ? 1 : -1;
            float maxSweep = 0.f;
            if (expandMode == ExpandMode::Center) {
                float availUp = std::max(0.f, topLaneY - minTopLane);
                float availDown = std::max(0.f, maxTopLane - topLaneY);
                maxSweep = std::min(float(px(22)), std::min(availUp, availDown));
            } else {
                float avail = curveDirection > 0 ? (maxTopLane - topLaneY) : (topLaneY - minTopLane);
                maxSweep = std::min(float(px(28)), std::max(0.f, avail));
            }

            float firstColDist = float(gap) + maxCapW * 0.5f + px(4);
            float leftMostX = (side == 2) ? (start + firstColDist)
                                          : (start - firstColDist - float(gridCols - 1) * colStride);
            float tiltSign = side == 2 ? 1.f : -1.f;
            float anchorLaneF = expandMode == ExpandMode::Center ? float(gridRows - 1) * 0.5f
                                                                 : (expandMode == ExpandMode::Up ? float(gridRows - 1) : 0.f);

            for (int i = 0; i < count; ++i) {
                int visualCol = 0, visualRow = 0, distCol = 0;
                if (opts.gridTopDown) {
                    visualCol = i / gridRows;
                    visualRow = i % gridRows;
                    distCol = (side == 2) ? visualCol : (gridCols - 1 - visualCol);
                } else {
                    distCol = i / gridRows;
                    visualRow = i % gridRows;
                    visualCol = (side == 2) ? distCol : (gridCols - 1 - distCol);
                }
                float colT = gridCols > 1 ? float(distCol) / (gridCols - 1) : 0.f;

                Cell cell;
                cell.gridC = visualCol;
                cell.gridR = visualRow;
                prepareText(cell, entries[i].name, maxCapW - 2 * textPadX);
                int textVisualW = (cell.caption.width + 1) / 2;
                int capW = std::clamp(textVisualW + 2 * textPadX, px(44), maxCapW);

                float sweepY = 0.f;
                if (expandMode == ExpandMode::Center) {
                    float rowNorm = gridRows > 1 ? (float(visualRow) / float(gridRows - 1)) * 2.f - 1.f : 0.f;
                    sweepY = rowNorm * maxSweep * std::pow(colT, 1.45f);
                    float tiltDeg = (0.3f + 2.8f * std::pow(colT, 1.05f)) * rowNorm;
                    cell.angle = tiltDeg * degToRad * tiltSign;
                } else {
                    sweepY = curveDirection * maxSweep * std::pow(colT, 1.50f);
                    float tiltDeg = 0.4f + 3.4f * std::pow(colT, 1.05f);
                    cell.angle = curveDirection * tiltDeg * degToRad * tiltSign;
                }

                cell.picX = leftMostX + visualCol * colStride;
                cell.picY = topLaneY + visualRow * laneStride + sweepY;
                cell.picW = float(thumb);
                cell.picH = float(thumb);
                float capOffset = thumb * 0.5f + px(5) + capH * 0.5f;
                cell.capX = cell.picX - std::sin(cell.angle) * capOffset;
                cell.capY = cell.picY + std::cos(cell.angle) * capOffset;
                cell.capW = float(capW);
                cell.capH = float(capH);
                float laneDist = std::abs(float(visualRow) - anchorLaneF);
                cell.drawLayer = distCol * 8 + int(std::round(laneDist * 2.f));
                cell.delay = (actionBottom && hasAction ? 0.015 : 0.0) + distCol * 0.015 + laneDist * 0.010;

                include(bounds, rotatedBounds(cell.picX, cell.picY, cell.picW, cell.picH, cell.angle));
                include(bounds, rotatedBounds(cell.capX, cell.capY, cell.capW, cell.capH, cell.angle));
                cells.push_back(std::move(cell));
            }
            if (hasAction) {
                float actX = actionBottom ? (start + inward() * float(gap + actionW * 0.5f))
                                          : (start + inward() * (firstColDist + (gridCols - 1) * colStride));
                float actY = actionBottom ? (bounds.bottom + px(12) + actionH * 0.5f)
                                          : (bounds.top - px(12) - actionH * 0.5f);
                actY = std::clamp(actY, float(work.top + margin + actionH * 0.5f),
                                  float(work.bottom - margin - actionH * 0.5f));
                explorer.angle = expandMode == ExpandMode::Center
                                     ? 0.f
                                     : (curveDirection * (actionBottom ? 0.4f : 2.4f) * degToRad * tiltSign);
                explorer.capX = actX;
                explorer.capY = actY;
                explorer.delay = actionBottom ? 0.0 : (gridCols * 0.015 + 0.015);
                include(bounds, rotatedBounds(explorer.capX, explorer.capY, explorer.capW, explorer.capH,
                                              explorer.angle));
            }
        }
    } else {
        // Classic single-column curved fan.
        gridCols = 1;
        gridRows = count;
        int room = side == 0 ? anchor.top - work.top
                 : side == 1 ? work.bottom - anchor.bottom
                 : side == 2 ? work.right - anchor.right
                             : anchor.left - work.left;
        int actionFootprint = hasAction ? (actionH + px(14)) : 0;
        bool compact = !vertical() && count > 7 && (room - actionFootprint) < count * px(86) + px(12);
        int thumbnail = vertical() ? px(64) : (compact ? px(60) : px(68));
        artworkMaxPx = thumbnail;
        int capH = px(27);
        int maxLabel = vertical() ? px(154) : std::min(px(232), width / 2 - thumbnail - px(24));
        maxLabel = std::max(maxLabel, px(110));
        int textPadX = px(12);
        int stride = vertical() ? px(164) : (compact ? px(74) : px(86));

        bool namesLeft = !vertical() &&
                         (center - work.left >= std::max(maxLabel, actionW) + thumbnail / 2 + gap + margin ||
                          center * 2 >= work.left + work.right);
        int curveDirection = vertical() ? (center * 2 > work.top + work.bottom ? -1 : 1) : (namesLeft ? 1 : -1);

        float maxSweep = float(px(vertical() ? 46 : 58));
        if (!vertical()) {
            int avail = curveDirection > 0 ? (work.right - margin - thumbnail / 2 - center)
                                           : (center - work.left - margin - thumbnail / 2);
            maxSweep = std::min(maxSweep, float(std::max(0, avail)));
        } else {
            int avail = curveDirection > 0 ? (work.bottom - margin - thumbnail / 2 - px(36) - center)
                                           : (center - work.top - margin - thumbnail / 2);
            maxSweep = std::min(maxSweep, float(std::max(0, avail)));
        }

        int totalSlots = count + (hasAction ? 1 : 0);
        auto tiltForSlot = [&](int slot) {
            float t = totalSlots > 1 ? float(slot) / (totalSlots - 1) : 0.f;
            float tiltDeg = vertical() ? (0.4f + 4.4f * std::pow(t, 1.05f))
                                       : (0.6f + 5.6f * std::pow(t, 1.05f));
            float tiltRad = tiltDeg * degToRad;
            if (side == 0 || side == 2)
                return curveDirection * tiltRad;
            return -curveDirection * tiltRad;
        };
        auto sweepForSlot = [&](int slot) {
            float t = totalSlots > 1 ? float(slot) / (totalSlots - 1) : 0.f;
            return curveDirection * maxSweep * std::pow(t, 1.55f);
        };

        float firstItemDist = float(gap) + (vertical() ? maxLabel * 0.5f : thumbnail * 0.5f);
        if (hasAction && actionBottom)
            firstItemDist += vertical() ? float(actionW + px(16)) : float(actionH + px(14));

        for (int i = 0; i < count; ++i) {
            int slot = i + (hasAction && actionBottom ? 1 : 0);
            wstring text = entries.empty() ? wstring(emptyCaption(loading, unreadable)) : entries[i].name;
            Cell cell;
            prepareText(cell, text, maxLabel - 2 * textPadX);
            int textVisualW = (cell.caption.width + 1) / 2;
            int capW = std::clamp(textVisualW + 2 * textPadX, px(48), maxLabel);

            cell.angle = tiltForSlot(slot);
            float sweep = sweepForSlot(slot);
            float along = start + inward() * (firstItemDist + i * stride);

            if (vertical()) {
                float minY = float(work.top + margin + thumbnail / 2);
                float maxY = std::max(minY, float(work.bottom - margin - thumbnail / 2 - capH - px(14)));
                float y = std::clamp(center + sweep, minY, maxY);
                cell.picX = along;
                cell.picY = y;
                cell.picW = float(thumbnail);
                cell.picH = float(thumbnail);
                float capOffset = thumbnail * 0.5f + px(8) + capH * 0.5f;
                cell.capX = along - std::sin(cell.angle) * capOffset;
                cell.capY = y + std::cos(cell.angle) * capOffset;
                cell.capW = float(capW);
                cell.capH = float(capH);
            } else {
                int minX = work.left + margin + thumbnail / 2 + (namesLeft ? maxLabel + gap : 0);
                int maxX = work.right - margin - thumbnail / 2 - (namesLeft ? 0 : maxLabel + gap);
                float x = std::clamp(center + sweep, float(minX), float(std::max(minX, maxX)));
                cell.picX = x;
                cell.picY = along;
                cell.picW = float(thumbnail);
                cell.picH = float(thumbnail);
                float sideSign = namesLeft ? -1.f : 1.f;
                float dist = thumbnail * 0.5f + gap + capW * 0.5f;
                cell.capX = x + sideSign * std::cos(cell.angle) * dist;
                cell.capY = along + sideSign * std::sin(cell.angle) * dist;
                cell.capW = float(capW);
                cell.capH = float(capH);
            }
            cell.delay = slot * 0.018;
            if (!entries.empty())
                include(bounds, rotatedBounds(cell.picX, cell.picY, cell.picW, cell.picH, cell.angle));
            include(bounds, rotatedBounds(cell.capX, cell.capY, cell.capW, cell.capH, cell.angle));
            cells.push_back(std::move(cell));
        }

        if (hasAction) {
            int slot = actionBottom ? 0 : count;
            explorer.angle = tiltForSlot(slot);
            float sweep = sweepForSlot(slot);
            explorer.delay = slot * 0.018;
            if (vertical()) {
                float along = actionBottom
                                  ? (start + inward() * float(gap + actionW * 0.5f))
                                  : (start + inward() * (firstItemDist + (count - 1) * stride +
                                                         maxLabel * 0.5f + px(14) + actionW * 0.5f));
                float minY = float(work.top + margin + actionH / 2);
                float maxY = std::max(minY, float(work.bottom - margin - actionH / 2));
                explorer.capX = along;
                explorer.capY = std::clamp(center + sweep, minY, maxY);
            } else {
                int minX = work.left + margin + thumbnail / 2 + (namesLeft ? maxLabel + gap : 0);
                int maxX = work.right - margin - thumbnail / 2 - (namesLeft ? 0 : maxLabel + gap);
                float colX = std::clamp(center + sweep, float(minX), float(std::max(minX, maxX)));
                // Flush-align outer edge with thumbnail column so bottom action sits directly above the icon.
                float sideSign = namesLeft ? -1.f : 1.f;
                float edgeOffset = actionW * 0.5f - thumbnail * 0.5f;
                float cx = colX + sideSign * std::cos(explorer.angle) * edgeOffset;
                cx = std::clamp(cx, float(work.left + margin + actionW * 0.5f),
                                std::max(float(work.left + margin + actionW * 0.5f),
                                         float(work.right - margin - actionW * 0.5f)));
                float actDist = actionBottom
                                    ? float(gap + actionH * 0.5f)
                                    : (firstItemDist + (count - 1) * stride + thumbnail * 0.5f + px(14) +
                                       actionH * 0.5f);
                explorer.capX = cx;
                explorer.capY = start + inward() * actDist + sideSign * std::sin(explorer.angle) * edgeOffset;
            }
            include(bounds,
                    rotatedBounds(explorer.capX, explorer.capY, explorer.capW, explorer.capH, explorer.angle));
        }
    }

    // Room for hover micro-scale, spring overshoot, and soft drop shadows.
    int padSide = px(20);
    int padFar = px(24);
    int padNear = px(14);
    bounds.left -= (side == 2 ? padNear : side == 3 ? padFar : padSide);
    bounds.right += (side == 3 ? padNear : side == 2 ? padFar : padSide);
    bounds.top -= (side == 1 ? padNear : side == 0 ? padFar : padSide);
    bounds.bottom += (side == 0 ? padNear : side == 1 ? padFar : padSide);

    // Keep the popup inside the dock's screen edge on the anchor side.
    if (side == 0)
        bounds.bottom = std::min(bounds.bottom, work.bottom);
    else if (side == 1)
        bounds.top = std::max(bounds.top, work.top);
    else if (side == 2)
        bounds.left = std::max(bounds.left, work.left);
    else
        bounds.right = std::min(bounds.right, work.right);

    auto translate = [&](Cell& part) {
        part.picX -= bounds.left;
        part.picY -= bounds.top;
        part.capX -= bounds.left;
        part.capY -= bounds.top;
    };
    for (auto& part : cells)
        translate(part);
    if (hasAction)
        translate(explorer);
    anchorX = (anchor.left + anchor.right) * 0.5f - bounds.left;
    anchorY = (anchor.top + anchor.bottom) * 0.5f - bounds.top;

    syncArtwork();
    rebakeSprites();

    if (bitmap && bounds.right - bounds.left == frame.right - frame.left &&
        bounds.bottom - bounds.top == frame.bottom - frame.top) {
        frame = bounds;
        return true;
    }
    frame = bounds;
    int bw = std::max(1, int(bounds.right - bounds.left));
    int bh = std::max(1, int(bounds.bottom - bounds.top));
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), bw, -bh, 1, 32, BI_RGB}};
    void* pixels = nullptr;
    auto next = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!next)
        return false;
    SelectObject(dc, next);
    if (bitmap)
        DeleteObject(bitmap);
    bitmap = next;
    bits = static_cast<RGBQUAD*>(pixels);
    return true;
}

void FolderStack::beginReveal() {
    if (revealed)
        return;
    KillTimer(window, revealTimer);
    revealed = true;
    if (!arrange()) {
        close();
        return;
    }
    setTooltip();
    animStart = seconds();
    lastFrame = animStart;
    if (!motion) {
        for (auto& cell : cells)
            cell.progress = {1.f, 0.f};
        explorer.progress = {1.f, 0.f};
    } else {
        for (auto& cell : cells)
            cell.progress = {0.f, 0.f};
        explorer.progress = {0.f, 0.f};
        SetTimer(window, frameTimer, 15, nullptr);
    }
    render();
    ShowWindow(window, SW_SHOW);
    if (shown())
        SetForegroundWindow(window);
}

void FolderStack::setHot(int index) {
    if (std::exchange(hot, index) == index)
        return;
    if (motion) {
        lastFrame = seconds();
        SetTimer(window, frameTimer, 15, nullptr);
    } else {
        for (size_t i = 0; i < cells.size(); ++i)
            cells[i].hover = {index == int(i) ? 1.f : 0.f, 0.f};
        explorer.hover = {index == explore ? 1.f : 0.f, 0.f};
        render();
    }
}

void FolderStack::moveFocus(UINT key) {
    int n = int(entries.size());
    if (!n && !hasAction)
        return;
    bool actionBottom = hasAction && opts.action == FolderAction::Bottom;
    bool actionTop = hasAction && opts.action == FolderAction::Top;

    if (key == VK_HOME || key == VK_END) {
        if (!n && !hasAction)
            return;
        if (key == VK_HOME)
            setHot(actionBottom ? explore : (n > 0 ? 0 : explore));
        else
            setHot(actionTop ? explore : (n > 0 ? n - 1 : explore));
        return;
    }
    if (gridActive && n > 0 && n == int(cells.size())) {
        auto findNearest = [&](int targetC, int targetR) {
            int best = 0, bestScore = INT_MAX;
            for (int i = 0; i < n; ++i) {
                int dc = std::abs(cells[i].gridC - targetC);
                int dr = std::abs(cells[i].gridR - targetR);
                int score = (dc == 0 && dr == 0) ? 0 : (dc * 100 + dr * 10);
                if (score < bestScore) {
                    bestScore = score;
                    best = i;
                }
            }
            return best;
        };
        bool actionVisualTop = hasAction && ((side == 0 && actionTop) || (side == 1 && actionBottom) ||
                                             (vertical() && actionTop));
        bool actionVisualBottom = hasAction && ((side == 0 && actionBottom) || (side == 1 && actionTop) ||
                                                (vertical() && actionBottom));
        int next = hot;
        if (hot == -1) {
            next = (key == VK_UP && actionVisualBottom) || (key == VK_DOWN && actionVisualTop) ? explore : 0;
        } else if (hot == explore) {
            if (key == VK_UP)
                next = findNearest(gridCols / 2, gridRows - 1);
            else if (key == VK_DOWN)
                next = findNearest(gridCols / 2, 0);
            else if (key == VK_LEFT)
                next = findNearest(gridCols - 1, 0);
            else
                next = findNearest(0, 0);
        } else {
            int c = cells[hot].gridC, r = cells[hot].gridR;
            if (key == VK_UP) {
                if (r > 0)
                    next = findNearest(c, r - 1);
                else if (actionVisualTop)
                    next = explore;
                else
                    next = findNearest(c, gridRows - 1);
            } else if (key == VK_DOWN) {
                if (r + 1 < gridRows)
                    next = findNearest(c, r + 1);
                else if (actionVisualBottom)
                    next = explore;
                else
                    next = findNearest(c, 0);
            } else if (key == VK_LEFT) {
                int nc = (c - 1 + gridCols) % gridCols;
                next = findNearest(nc, r);
            } else if (key == VK_RIGHT) {
                int nc = (c + 1) % gridCols;
                next = findNearest(nc, r);
            }
        }
        setHot(next);
        return;
    }

    // Ordered list from near-dock to far-from-dock.
    vector<int> order;
    if (actionBottom)
        order.push_back(explore);
    for (int i = 0; i < n; ++i)
        order.push_back(i);
    if (actionTop)
        order.push_back(explore);
    if (order.empty())
        return;

    int step = 0;
    if (side == 0)
        step = (key == VK_UP || key == VK_RIGHT) ? 1 : -1;
    else if (side == 1)
        step = (key == VK_DOWN || key == VK_RIGHT) ? 1 : -1;
    else if (side == 2)
        step = (key == VK_RIGHT || key == VK_DOWN) ? 1 : -1;
    else
        step = (key == VK_LEFT || key == VK_DOWN) ? 1 : -1;

    auto it = std::find(order.begin(), order.end(), hot);
    if (it == order.end()) {
        setHot(step > 0 ? order.front() : order.back());
        return;
    }
    int pos = int(it - order.begin());
    int nextPos = (pos + step + int(order.size())) % int(order.size());
    setHot(order[nextPos]);
}

void FolderStack::render() {
    if (!bits)
        return;
    int W = frame.right - frame.left;
    int H = frame.bottom - frame.top;
    if (W <= 0 || H <= 0)
        return;
    std::fill_n(bits, size_t(W) * H, RGBQUAD{});

    // Pure affine bilinear blit of pre-rendered normal/hovered sprites (zero per-frame SDF/exp).
    auto blitSprite = [&](const CachedSprite& sprite, float cx, float cy, float sc, float angle, float alpha,
                          float h) {
        if (!sprite.width || !sprite.height || sprite.normal.empty() || alpha <= 0.002f)
            return;
        float cosA = std::cos(angle), sinA = std::sin(angle);
        float invSc = 1.f / sc;
        float du_dx = cosA * invSc, dv_dx = -sinA * invSc;
        float du_dy = sinA * invSc, dv_dy = cosA * invSc;

        float left = -sprite.centerX * sc, right = (sprite.width - sprite.centerX) * sc;
        float top = -sprite.centerY * sc, bottom = (sprite.height - sprite.centerY) * sc;
        float xs[4] = {
            cx + left * cosA - top * sinA,
            cx + right * cosA - top * sinA,
            cx + left * cosA - bottom * sinA,
            cx + right * cosA - bottom * sinA,
        };
        float ys[4] = {
            cy + left * sinA + top * cosA,
            cy + right * sinA + top * cosA,
            cy + left * sinA + bottom * cosA,
            cy + right * sinA + bottom * cosA,
        };
        int x0 = std::max(0, int(std::floor(std::min({xs[0], xs[1], xs[2], xs[3]}))));
        int x1 = std::min(W, int(std::ceil(std::max({xs[0], xs[1], xs[2], xs[3]}))));
        int y0 = std::max(0, int(std::floor(std::min({ys[0], ys[1], ys[2], ys[3]}))));
        int y1 = std::min(H, int(std::ceil(std::max({ys[0], ys[1], ys[2], ys[3]}))));
        if (x0 >= x1 || y0 >= y1)
            return;

        int sw = sprite.width, sh = sprite.height;
        bool blendHover = h > 0.002f && h < 0.998f && !sprite.hovered.empty();
        const RGBQUAD* primary =
            (h >= 0.998f && !sprite.hovered.empty()) ? sprite.hovered.data() : sprite.normal.data();
        const RGBQUAD* secondary = blendHover ? sprite.hovered.data() : nullptr;

        for (int y = y0; y < y1; ++y) {
            auto* row = bits + size_t(y) * W;
            float dy = y + 0.5f - cy;
            float dx0 = x0 + 0.5f - cx;
            float u = dx0 * du_dx + dy * du_dy + sprite.centerX - 0.5f;
            float v = dx0 * dv_dx + dy * dv_dy + sprite.centerY - 0.5f;
            for (int x = x0; x < x1; ++x, u += du_dx, v += dv_dx) {
                if (u < -0.5f || v < -0.5f || u > sw - 0.5f || v > sh - 0.5f)
                    continue;
                int ix = int(std::floor(u)), iy = int(std::floor(v));
                float fx = u - ix, fy = v - iy;
                float w00 = (1.f - fx) * (1.f - fy), w10 = fx * (1.f - fy);
                float w01 = (1.f - fx) * fy, w11 = fx * fy;

                float sr, sg, sb, sa;
                if (ix >= 0 && iy >= 0 && ix + 1 < sw && iy + 1 < sh) {
                    const RGBQUAD* r0 = primary + size_t(iy) * sw + ix;
                    const RGBQUAD* r1 = r0 + sw;
                    const RGBQUAD p00 = r0[0], p10 = r0[1], p01 = r1[0], p11 = r1[1];
                    sb = p00.rgbBlue * w00 + p10.rgbBlue * w10 + p01.rgbBlue * w01 + p11.rgbBlue * w11;
                    sg = p00.rgbGreen * w00 + p10.rgbGreen * w10 + p01.rgbGreen * w01 + p11.rgbGreen * w11;
                    sr = p00.rgbRed * w00 + p10.rgbRed * w10 + p01.rgbRed * w01 + p11.rgbRed * w11;
                    sa = (p00.rgbReserved * w00 + p10.rgbReserved * w10 + p01.rgbReserved * w01 +
                          p11.rgbReserved * w11) *
                         (1.f / 255.f);
                    if (secondary) {
                        const RGBQUAD* s0 = secondary + size_t(iy) * sw + ix;
                        const RGBQUAD* s1 = s0 + sw;
                        const RGBQUAD q00 = s0[0], q10 = s0[1], q01 = s1[0], q11 = s1[1];
                        float hb = q00.rgbBlue * w00 + q10.rgbBlue * w10 + q01.rgbBlue * w01 + q11.rgbBlue * w11;
                        float hg = q00.rgbGreen * w00 + q10.rgbGreen * w10 + q01.rgbGreen * w01 + q11.rgbGreen * w11;
                        float hr = q00.rgbRed * w00 + q10.rgbRed * w10 + q01.rgbRed * w01 + q11.rgbRed * w11;
                        float ha = (q00.rgbReserved * w00 + q10.rgbReserved * w10 + q01.rgbReserved * w01 +
                                    q11.rgbReserved * w11) *
                                   (1.f / 255.f);
                        sb = std::lerp(sb, hb, h);
                        sg = std::lerp(sg, hg, h);
                        sr = std::lerp(sr, hr, h);
                        sa = std::lerp(sa, ha, h);
                    }
                } else {
                    auto at = [&](const RGBQUAD* buf, int sx, int sy) -> RGBQUAD {
                        if (sx < 0 || sy < 0 || sx >= sw || sy >= sh)
                            return {};
                        return buf[size_t(sy) * sw + sx];
                    };
                    RGBQUAD p00 = at(primary, ix, iy), p10 = at(primary, ix + 1, iy);
                    RGBQUAD p01 = at(primary, ix, iy + 1), p11 = at(primary, ix + 1, iy + 1);
                    sb = p00.rgbBlue * w00 + p10.rgbBlue * w10 + p01.rgbBlue * w01 + p11.rgbBlue * w11;
                    sg = p00.rgbGreen * w00 + p10.rgbGreen * w10 + p01.rgbGreen * w01 + p11.rgbGreen * w11;
                    sr = p00.rgbRed * w00 + p10.rgbRed * w10 + p01.rgbRed * w01 + p11.rgbRed * w11;
                    sa = (p00.rgbReserved * w00 + p10.rgbReserved * w10 + p01.rgbReserved * w01 +
                          p11.rgbReserved * w11) *
                         (1.f / 255.f);
                    if (secondary) {
                        RGBQUAD q00 = at(secondary, ix, iy), q10 = at(secondary, ix + 1, iy);
                        RGBQUAD q01 = at(secondary, ix, iy + 1), q11 = at(secondary, ix + 1, iy + 1);
                        float hb = q00.rgbBlue * w00 + q10.rgbBlue * w10 + q01.rgbBlue * w01 + q11.rgbBlue * w11;
                        float hg = q00.rgbGreen * w00 + q10.rgbGreen * w10 + q01.rgbGreen * w01 + q11.rgbGreen * w11;
                        float hr = q00.rgbRed * w00 + q10.rgbRed * w10 + q01.rgbRed * w01 + q11.rgbRed * w11;
                        float ha = (q00.rgbReserved * w00 + q10.rgbReserved * w10 + q01.rgbReserved * w01 +
                                    q11.rgbReserved * w11) *
                                   (1.f / 255.f);
                        sb = std::lerp(sb, hb, h);
                        sg = std::lerp(sg, hg, h);
                        sr = std::lerp(sr, hr, h);
                        sa = std::lerp(sa, ha, h);
                    }
                }
                if (sa <= 0.002f)
                    continue;
                blendOver(row[x], sr * alpha, sg * alpha, sb * alpha, sa * alpha);
            }
        }
    };

    auto drawCell = [&](const Cell& cell, bool includePic) {
        float p = cell.progress.value;
        float h = cell.hover.value;
        float alpha = std::clamp(p * 1.45f, 0.f, 1.f);
        if (alpha <= 0.002f)
            return;
        float angle = cell.angle * std::clamp(p, 0.f, 1.15f);
        float capSc = std::max(0.1f, std::lerp(0.55f, 1.f, p) * (1.f + (includePic ? 0.028f : 0.042f) * h));
        float lift = includePic ? 0.f : (2.0f * dpi * h);
        float capX = std::lerp(anchorX, cell.capX, p) + (vertical() ? inward() * lift : 0.f);
        float capY = std::lerp(anchorY, cell.capY, p) + (vertical() ? 0.f : inward() * lift);
        blitSprite(cell.capSprite, capX, capY, capSc, angle, alpha, h);
        if (includePic) {
            float picSc = std::max(0.1f, std::lerp(0.55f, 1.f, p) * (1.f + 0.06f * h));
            float picX = std::lerp(anchorX, cell.picX, p);
            float picY = std::lerp(anchorY, cell.picY, p);
            blitSprite(cell.picSprite, picX, picY, picSc, angle, alpha, h);
        }
    };

    // Draw farthest-to-nearest so near items sit in front while emerging from the folder anchor.
    if (hasAction && opts.action == FolderAction::Top)
        drawCell(explorer, false);
    if (gridActive) {
        vector<int> order;
        order.reserve(cells.size());
        for (int i = 0; i < int(cells.size()); ++i)
            order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return cells[a].drawLayer > cells[b].drawLayer;
        });
        for (int idx : order)
            drawCell(cells[idx], !entries.empty());
    } else {
        for (int i = int(cells.size()) - 1; i >= 0; --i)
            drawCell(cells[i], !entries.empty());
    }
    if (hasAction && opts.action == FolderAction::Bottom)
        drawCell(explorer, false);
    present();
}

void FolderStack::present() {
    POINT dest{frame.left, frame.top}, origin{};
    SIZE size{frame.right - frame.left, frame.bottom - frame.top};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, &dest, &size, dc, &origin, 0, &blend, ULW_ALPHA);
}

void FolderStack::animate() {
    double now = seconds();
    double dt = std::clamp(now - lastFrame, 0.001, 0.05);
    lastFrame = now;
    bool moving = false;

    auto stepCell = [&](Cell& cell, int index) {
        if (retiring) {
            moving |= cell.progress.step(0.f, dt, motion, 28.f, 0.f);
            moving |= cell.hover.step(0.f, dt, motion, 30.f, 0.f);
            return;
        }
        double elapsed = now - animStart;
        if (elapsed >= cell.delay)
            moving |= cell.progress.step(1.f, dt, motion, 17.f, 15.f);
        else
            moving = true;
        float hoverGoal = hot == index ? 1.f : 0.f;
        moving |= cell.hover.step(hoverGoal, dt, motion, 24.f, 0.f);
    };

    for (size_t i = 0; i < cells.size(); ++i)
        stepCell(cells[i], entries.empty() ? -100 : int(i));
    if (hasAction)
        stepCell(explorer, explore);

    if (retiring) {
        bool allGone = !hasAction || explorer.progress.value <= 0.02f;
        for (const auto& cell : cells)
            allGone = allGone && cell.progress.value <= 0.02f;
        if (allGone || now - retireStart >= 0.17) {
            close();
            return;
        }
    }

    render();
    if (!moving && !retiring)
        KillTimer(window, frameTimer);
}

void FolderStack::refreshItems(UINT_PTR generation) {
    if (!shown() || !job || job->generation != generation)
        return;
    bool first = loading;
    {
        std::lock_guard lock(job->lock);
        entries = job->entries;
        totalCount = job->totalCount;
        unreadable = job->unreadable;
    }
    loading = false;
    if (!revealed) {
        beginReveal();
        return;
    }
    if (first) {
        if (!arrange()) {
            close();
            return;
        }
        setTooltip();
        animStart = seconds();
        lastFrame = animStart;
        for (auto& cell : cells)
            cell.progress = motion ? Motion{0.f, 0.f} : Motion{1.f, 0.f};
        explorer.progress = motion ? Motion{0.f, 0.f} : Motion{1.f, 0.f};
        if (motion)
            SetTimer(window, frameTimer, 15, nullptr);
    } else {
        syncArtwork();
    }
    render();
}

void FolderStack::setTooltip() {
    if (tooltip)
        DestroyWindow(std::exchange(tooltip, nullptr));
    tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX,
                              0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!tooltip)
        return;
    SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, px(360));
    for (size_t i = 0; i < entries.size() && i < cells.size(); ++i) {
        if (!cells[i].caption.truncated)
            continue;
        RECT box = rotatedBounds(cells[i].capX, cells[i].capY, cells[i].capW, cells[i].capH, cells[i].angle);
        TOOLINFOW tool{sizeof tool, TTF_SUBCLASS, window, i + 1, box};
        tool.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, LPARAM(&tool));
    }
    if (hasAction && (explorer.caption.truncated || explorer.caption.display != explorerFullCaption)) {
        RECT box = rotatedBounds(explorer.capX, explorer.capY, explorer.capW, explorer.capH, explorer.angle);
        TOOLINFOW tool{sizeof tool, TTF_SUBCLASS, window, entries.size() + 1, box};
        tool.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, LPARAM(&tool));
    }
}

int FolderStack::hit(POINT p) const {
    if (!revealed)
        return -1;
    if (hasAction &&
        hitRotatedBox(p, explorer.capX, explorer.capY, explorer.capW, explorer.capH, explorer.angle, float(px(2))))
        return explore;
    for (size_t i = 0; i < entries.size() && i < cells.size(); ++i) {
        const auto& cell = cells[i];
        if (hitRotatedBox(p, cell.picX, cell.picY, cell.picW, cell.picH, cell.angle, float(px(2))) ||
            hitRotatedBox(p, cell.capX, cell.capY, cell.capW, cell.capH, cell.angle, float(px(2))))
            return int(i);
    }
    return -1;
}

void FolderStack::activate(int index) {
    if (index == explore && !hasAction)
        return;
    if (index != explore && (index < 0 || index >= int(entries.size())))
        return;
    auto path = index == explore ? folder : folder / entries[index].name;
    dismiss();
    if (index == explore &&
        INT_PTR(ShellExecuteW(hub, L"explore", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32)
        return;
    openPath(path);
}

LRESULT CALLBACK FolderStack::proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto self = reinterpret_cast<FolderStack*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self || hwnd != self->window)
        return DefWindowProcW(hwnd, msg, w, l);
    POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (msg) {
    case ready:
        self->refreshItems(w);
        return 0;
    case WM_TIMER:
        if (w == revealTimer)
            self->beginReveal();
        else if (w == frameTimer)
            self->animate();
        return 0;
    case WM_NCHITTEST:
        ScreenToClient(hwnd, &p);
        return self->retiring || !self->revealed || self->hit(p) == -1 ? HTTRANSPARENT : HTCLIENT;
    case WM_MOUSEMOVE: {
        if (!self->tracking) {
            TRACKMOUSEEVENT event{sizeof event, TME_LEAVE, hwnd, 0};
            self->tracking = TrackMouseEvent(&event) != FALSE;
        }
        if (p.x == self->lastMouse.x && p.y == self->lastMouse.y)
            return 0;
        self->lastMouse = p;
        self->setHot(self->hit(p));
        return 0;
    }
    case WM_MOUSELEAVE:
        self->tracking = false;
        self->lastMouse = {-100000, -100000};
        self->setHot(-1);
        return 0;
    case WM_LBUTTONDOWN:
        self->pressed = self->hit(p);
        return 0;
    case WM_LBUTTONUP: {
        int index = self->hit(p);
        if (std::exchange(self->pressed, -1) == index && index != -1)
            self->activate(index);
        return 0;
    }
    case WM_NOTIFY: {
        auto* tip = reinterpret_cast<NMTTDISPINFOW*>(l);
        if (tip->hdr.hwndFrom == self->tooltip && tip->hdr.code == TTN_GETDISPINFOW) {
            if (tip->hdr.idFrom >= 1 && tip->hdr.idFrom <= self->entries.size())
                tip->lpszText = self->entries[tip->hdr.idFrom - 1].name.data();
            else if (tip->hdr.idFrom == self->entries.size() + 1)
                tip->lpszText = self->explorerFullCaption.data();
        }
        break;
    }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) {
            self->dismiss();
            return 0;
        }
        if (w == VK_UP || w == VK_DOWN || w == VK_LEFT || w == VK_RIGHT || w == VK_HOME || w == VK_END) {
            self->moveFocus(UINT(w));
            return 0;
        }
        if (w == VK_RETURN) {
            if (self->hot != -1)
                self->activate(self->hot);
            else if (!self->entries.empty())
                self->activate(0);
            else if (self->hasAction)
                self->activate(explore);
            return 0;
        }
        break;
    case WM_CLOSE:
        self->dismiss();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE && self->revealed)
            self->dismiss();
        break;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

void FolderStack::notifyDock() const {
    PostMessageW(source, changed, 0, 0);
    PostMessageW(hub, RECHECK, 0, 0);
}

bool FolderStack::open(HWND dock, HWND controller, int index, fs::path path, RECT workArea, RECT iconAnchor,
                       int dockSide, float scale, bool dark, bool animated, Options options,
                       std::function<void(const fs::path&)> launch) {
    close();
    dpi = scale;
    side = dockSide;
    darkMode = dark;
    opts = options;
    work = workArea;
    anchor = iconAnchor;

    int perCol = std::clamp(opts.limit, 1, maxEntries);
    int room = side == 0 ? anchor.top - work.top
             : side == 1 ? work.bottom - anchor.bottom
             : side == 2 ? work.right - anchor.right
                         : anchor.left - work.left;
    int actionReserve = opts.action != FolderAction::Hidden ? px(vertical() ? 52 : 48) : px(12);
    if (opts.grid) {
        int reqCols = std::clamp(opts.gridCols, 2, 5);
        int requested = std::clamp(perCol * reqCols, 1, maxGridEntries);
        if (!vertical()) {
            int maxCols = std::clamp((int(work.right - work.left) - px(48)) / px(112), 1, 5);
            int maxRows = std::max(0, (room - actionReserve - px(20)) / px(88));
            limit = std::clamp(maxRows * maxCols, 0, requested);
        } else {
            int maxLanes = std::clamp((int(work.bottom - work.top) - px(48) - actionReserve) / px(92), 1, 5);
            int maxCols = std::max(0, (room - px(24)) / px(112));
            limit = std::clamp(maxLanes * maxCols, 0, requested);
        }
    } else {
        int stride = px(vertical() ? 164 : (perCol > 7 ? 74 : 86));
        limit = std::clamp((room - actionReserve) / std::max(1, stride), 0, perCol);
    }
    if (!limit)
        return false;

    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"PrismDock.FolderStack";
    cls.lpfnWndProc = proc;
    cls.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassW(&cls);
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, cls.lpszClassName,
                             i18n::tr(L"文件夹快速浏览"), WS_POPUP, 0, 0, 1, 1, controller, nullptr, cls.hInstance,
                             this);
    if (!window)
        return false;
    source = dock;
    hub = controller;
    tile = index;
    folder = std::move(path);
    openPath = std::move(launch);
    motion = animated;
    loading = true;
    revealed = false;
    totalCount = 0;
    lastMouse = {-100000, -100000};
    dc = CreateCompatibleDC(nullptr);
    font = CreateFontW(-px(12.5f), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, i18n::fontFace());
    font2x = CreateFontW(-px(25.f), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                         DEFAULT_PITCH, i18n::fontFace());
    if (!dc || !font || !font2x) {
        close();
        return false;
    }
    static UINT_PTR generation = 0;
    job = std::make_shared<Job>();
    job->generation = ++generation;
    std::thread(enumerate, job, folder, limit, opts.sort, window).detach();
    // Wait up to ~50ms for fast local folders so the stack opens once with real entries.
    SetTimer(window, revealTimer, 50, nullptr);
    notifyDock();
    return true;
}

void FolderStack::setDark(bool dark) {
    if (darkMode == dark)
        return;
    darkMode = dark;
    if (shown() && revealed) {
        rebakeSprites();
        render();
    }
}

void FolderStack::outsideClick(POINT p) {
    if (!shown())
        return;
    auto under = WindowFromPoint(p);
    if (under == source)
        return;
    ScreenToClient(window, &p);
    if (under != window || hit(p) == -1)
        dismiss();
}

void FolderStack::dismiss() {
    if (!shown())
        return;
    if (!motion || !revealed) {
        close();
        return;
    }
    retiring = true;
    KillTimer(window, revealTimer);
    if (job)
        job->canceled = true;
    if (tooltip)
        DestroyWindow(std::exchange(tooltip, nullptr));
    SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    retireStart = lastFrame = seconds();
    SetTimer(window, frameTimer, 15, nullptr);
    notifyDock();
}

void FolderStack::close() {
    auto old = std::exchange(window, nullptr);
    if (!old)
        return;
    if (job) {
        job->canceled = true;
        job.reset();
    }
    if (tooltip)
        DestroyWindow(std::exchange(tooltip, nullptr));
    DestroyWindow(old);
    if (dc)
        DeleteDC(std::exchange(dc, nullptr));
    if (bitmap)
        DeleteObject(std::exchange(bitmap, nullptr));
    if (font)
        DeleteObject(std::exchange(font, nullptr));
    if (font2x)
        DeleteObject(std::exchange(font2x, nullptr));
    bits = nullptr;
    frame = {};
    cells.clear();
    entries.clear();
    explorerFullCaption.clear();
    totalCount = 0;
    hot = pressed = -1;
    hasAction = gridActive = false;
    revealed = retiring = tracking = loading = unreadable = false;
    notifyDock();
}

FolderStack::~FolderStack() { close(); }

// Preserve the original folder artwork with a subtle brightness lift and soft activation glow halo.
integration::Icon FolderStack::activeFolderIcon(const integration::Icon& source, bool dark) {
    if (!source || !source->image)
        return source;
    static std::weak_ptr<integration::Asset> lastSource[2];
    static integration::Icon cached[2];
    int slot = dark ? 1 : 0;
    if (auto prev = lastSource[slot].lock(); prev && prev.get() == source.get() && cached[slot])
        return cached[slot];

    auto* factory = wicFactory();
    if (!factory)
        return source;
    ComPtr<IWICBitmap> wicBmp;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateBitmapFromHICON(source->image, &wicBmp)) ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(wicBmp.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom)))
        return source;
    UINT srcW = 0, srcH = 0;
    if (FAILED(converter->GetSize(&srcW, &srcH)) || !srcW || !srcH)
        return source;
    vector<RGBQUAD> src(size_t(srcW) * srcH);
    if (FAILED(converter->CopyPixels(nullptr, srcW * 4, UINT(src.size() * 4),
                                     reinterpret_cast<BYTE*>(src.data()))))
        return source;

    constexpr int size = 128;
    constexpr int inset = 7;
    constexpr int drawSize = size - 2 * inset;
    auto scaled = resampleArea(src.data(), int(srcW), int(srcH), int(srcW), drawSize, drawSize);

    auto dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB}};
    void* pixels = nullptr;
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap) {
        DeleteDC(dc);
        return source;
    }
    auto* bits = static_cast<RGBQUAD*>(pixels);
    constexpr float center = size * 0.5f;
    float glowR = dark ? 158.f : 62.f;
    float glowG = dark ? 208.f : 142.f;
    float glowB = dark ? 255.f : 242.f;
    float glowPeak = dark ? 0.34f : 0.25f;

    // Compose soft radial activation aura behind the brightened original folder icon (straight alpha).
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float dx = (x + 0.5f - center) / (size * 0.5f);
            float dy = (y + 0.5f - center) / (size * 0.5f);
            float dist = std::hypot(dx, dy);
            float radial = std::max(0.f, 1.f - dist);
            float haloA = glowPeak * radial * radial * (3.f - 2.f * radial);
            float pr = glowR * haloA, pg = glowG * haloA, pb = glowB * haloA, pa = haloA;

            int sx = x - inset, sy = y - inset;
            if (sx >= 0 && sy >= 0 && sx < drawSize && sy < drawSize) {
                const auto& fg = scaled[size_t(sy) * drawSize + sx];
                float fa = fg.rgbReserved * (1.f / 255.f);
                if (fa > 0.f) {
                    // Subtle warmth-preserving brightness lift while keeping original artwork intact.
                    float lift = dark ? 9.f : 6.f;
                    float fr = std::min(255.f * fa, fg.rgbRed * 1.04f + lift * fa);
                    float fg_ = std::min(255.f * fa, fg.rgbGreen * 1.04f + lift * fa);
                    float fb = std::min(255.f * fa, fg.rgbBlue * 1.03f + lift * 0.7f * fa);
                    float inv = 1.f - fa;
                    pr = fr + pr * inv;
                    pg = fg_ + pg * inv;
                    pb = fb + pb * inv;
                    pa = fa + pa * inv;
                }
            }
            if (pa <= 0.002f) {
                bits[y * size + x] = {};
            } else {
                float invA = 1.f / pa;
                bits[y * size + x] = {BYTE(std::clamp(pb * invA + 0.5f, 0.f, 255.f)),
                                      BYTE(std::clamp(pg * invA + 0.5f, 0.f, 255.f)),
                                      BYTE(std::clamp(pr * invA + 0.5f, 0.f, 255.f)),
                                      BYTE(std::clamp(pa * 255.f + 0.5f, 0.f, 255.f))};
            }
        }
    }

    auto mask = zeroMask(size, size);
    ICONINFO icon{TRUE, 0, 0, mask, bitmap};
    auto asset = std::make_shared<integration::Asset>();
    if (mask)
        asset->image = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(bitmap);
    DeleteDC(dc);
    if (asset->image) {
        lastSource[slot] = source;
        cached[slot] = asset;
        return asset;
    }
    return source;
}
