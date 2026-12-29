#pragma once
#include "integration.h"

namespace integration {
// AppsFolder can keep the Start menu and application model DLLs resident for
// the process lifetime. Resolve a whole cache miss batch in one transient STA.
class IconBatch {
    struct Slot;
    Slot* slot{};
    HANDLE section{}, request{}, ready{}, process{};
    bool start();
    bool transfer();

  public:
    IconBatch() = default;
    IconBatch(const IconBatch&) = delete;
    ~IconBatch();
    Icon resolve(const Pin& pin);
    vector<Pin> applications(bool targets = false);
    static inline bool enabled = false;
    static int run(const wchar_t* args);
};
} // namespace integration
