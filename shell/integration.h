#pragma once
#include "core/config.h"
#include <functional>
#include <condition_variable>
namespace integration {
struct Asset {
    HICON image{};
    wstring target, id, path;
    ~Asset() {
        if (image)
            DestroyIcon(image);
    }
};
using Icon = std::shared_ptr<Asset>;
Icon load(const Pin&, int binState = -1);
struct Window {
    HWND h;
    wstring exe, id;
    bool tray = false;
};
vector<Window> windows(bool needIds);
wstring fileTarget(const wstring&);
wstring explorerPath(HWND);
bool clientMatch(const wstring& path, const wstring& exe);
bool matches(const Window&, const Pin&, const Icon&);
void activate(HWND);
void launch(HWND, const wstring&);
void recycle(HWND, const vector<wstring>&);
bool binFull();
wstring title(const Pin&);
struct Loader {
    HWND notify{};
    std::thread thread;
    std::mutex lock;
    std::condition_variable cv;
    vector<Pin> pending;
    vector<Icon> result;
    wstring dragPath;
    Icon dragResult;
    void requestDrag(wstring);
    Icon takeDrag();
    int generation = 0, done = 0;
    bool quitting = false, checkBin = true;
    std::atomic<int> binState{-1};
    void refreshBin();
    void start(HWND);
    void request(const vector<Pin>&);
    bool take(vector<Icon>&);
    ~Loader();
};
class DropTarget final : public IDropTarget {
    ULONG refs = 1;
    bool accepted = false;

  public:
    std::function<bool()> allow;
    std::function<bool(POINT, bool)> hover;
    std::function<void(wstring)> preview;
    std::function<void(vector<wstring>, bool)> add;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (!p)
            return E_POINTER;
        *p = nullptr;
        if (id != IID_IUnknown && id != IID_IDropTarget)
            return E_NOINTERFACE;
        *p = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = --refs;
        if (!n)
            delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject*, DWORD, POINTL, DWORD*) override;
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD*) override;
    HRESULT STDMETHODCALLTYPE DragLeave() override;
    HRESULT STDMETHODCALLTYPE Drop(IDataObject*, DWORD, POINTL, DWORD*) override;
};
} // namespace integration
