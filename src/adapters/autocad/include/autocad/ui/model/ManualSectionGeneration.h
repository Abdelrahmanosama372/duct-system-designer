#pragma once
#include "autocad/ui/platform/Mfc.h"

namespace ManualSectionGeneration {
inline constexpr UINT Changed = WM_APP + 103;
enum class Action { Generate, Open, Regenerate, Remove, ToggleRegion, ReverseRegion, SaveRegion };

struct Record {
    CString name, path;
    bool visible = false, needs_regeneration = false;
};

struct Status {
    bool busy = false, completed = false, success = false;
    CString message;
    Action action = Action::Generate;
};

struct Handlers {
    bool (*generate)(HWND, const CString &) = nullptr;
    bool (*action)(HWND, const CString &, Action) = nullptr;
    Status (*status)(HWND) = nullptr;
    std::vector<Record> (*list)() = nullptr;
    CString (*validate)(const CString &) = nullptr;
    void (*detach)(HWND) = nullptr;
};

inline Handlers handlers;

inline void SetHandlers(Handlers value) {
    handlers = value;
}

inline Status Read(HWND owner) {
    return handlers.status ? handlers.status(owner) : Status{false, true, false, L"Section generation is unavailable."};
}

inline bool Generate(HWND owner, const CString &name) {
    return handlers.generate && handlers.generate(owner, name);
}

inline bool Request(HWND owner, const CString &path, Action action) {
    return handlers.action && handlers.action(owner, path, action);
}

inline std::vector<Record> List() {
    return handlers.list ? handlers.list() : std::vector<Record>{};
}

inline CString Validate(const CString &name) {
    return handlers.validate ? handlers.validate(name) : CString{};
}

inline void Detach(HWND owner) {
    if (handlers.detach)
        handlers.detach(owner);
}
} // namespace ManualSectionGeneration
