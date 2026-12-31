#pragma once
#include "core/config.h"
#include <functional>
#include <set>
#include <condition_variable>
namespace integration {
bool desktopBinHidden();
bool setDesktopBinHidden(bool hidden);
bool ensureBin(vector<Pin>& pins);
struct Asset {
    HICON image{};
    SIZE artwork{};
    wstring target, id, path;
    ~Asset() {
        if (image)
            DestroyIcon(image);
    }
};
using Icon = std::shared_ptr<Asset>;
Icon load(const Pin&, int binState = -1);
Icon fileThumbnail(const fs::path&);
struct Window {
    HWND h;
    wstring exe, id;
    bool tray = false;
    wstring folder, location;
};
vector<Window> windows(bool needIds, bool folders = true);
wstring fileTarget(const wstring&);
bool samePath(std::wstring_view a, std::wstring_view b);
struct Caption {
    wstring name, detail;
};
Caption windowCaption(const Window& window);
bool clientMatch(const wstring& path, const wstring& exe);
bool matches(const Window&, const Pin&, const Icon&);
void activate(HWND);
struct FileActions {
    fs::path location;
    bool administrator = false;
};
FileActions fileActions(const Pin&);
bool openFileLocation(const fs::path&);
HRESULT launchAsAdministrator(HWND, const Pin&);
bool launch(HWND, const Pin&);
wstring droppedWebLink(IDataObject*);
bool isWeb(const wstring&);
wstring webHost(const wstring&);
bool resolveShortcut(Pin&);
vector<Pin> steamApps();
using PinKey = std::pair<wstring, wstring>;
PinKey pinKey(const Pin& pin);
void recycle(HWND, const vector<wstring>&);
bool binFull();
wstring title(const Pin&, bool menu = false);
struct Loader {
    HWND notify{};
    std::thread thread;
    std::mutex lock;
    std::condition_variable cv;
    bool scanPending = false, scanIds = false, scanReady = false;
    vector<Window> tasks;
    void requestScan(bool ids);
    vector<Window> takeScan();
    vector<Pin> appTargets;
    wstring jumpAppId(const Pin&, const Icon&, const vector<Window>&);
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
    wstring web;

  public:
    std::function<bool()> allow, canPin;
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
