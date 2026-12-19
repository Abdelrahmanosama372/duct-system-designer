#pragma once
#include "autocad/ui/platform/Mfc.h"

// Palette-to-editor bridge, following the existing level-area handler pattern.
// The ObjectARX adapter owns the temporary region; no drawing data is stored here.
namespace ManualSectionSelection {
inline constexpr UINT Changed = WM_APP + 102;

struct Status {
    bool busy = false, selected = false;
    CString message;
};

struct Handlers {
    bool (*request)(HWND, int) = nullptr;
    void (*direction)(HWND, int) = nullptr;
    void (*clear)(HWND) = nullptr;
    Status (*status)(HWND) = nullptr;
    void (*name)(HWND, const CString &) = nullptr;
};

inline Handlers handlers;

inline void SetHandlers(Handlers value) {
    handlers = value;
}

inline Status Read(HWND owner) {
    return handlers.status ? handlers.status(owner) : Status{false, false, L"Section selection is unavailable."};
}

inline bool Request(HWND owner, int direction) {
    return handlers.request && handlers.request(owner, direction);
}

inline void SetDirection(HWND owner, int direction) {
    if (handlers.direction)
        handlers.direction(owner, direction);
}

inline void SetName(HWND owner, const CString &name) {
    if (handlers.name)
        handlers.name(owner, name);
}

inline void Clear(HWND owner) {
    if (handlers.clear)
        handlers.clear(owner);
}
} // namespace ManualSectionSelection
