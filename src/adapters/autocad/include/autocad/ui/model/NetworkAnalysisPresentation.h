#pragma once
#include "autocad/ui/platform/Mfc.h"
#include <array>

// Transient, per-drawing presentation state; never persisted as network/domain data.
struct NetworkAnalysisPresentation {
    enum class Phase { Hidden, Running, Passed, Failed, Outdated };
    enum class Check { Pending, Checking, Passed, Failed, NotRun };
    static constexpr const wchar_t* Labels[]={L"Duct segments",L"Root segment",
        L"Segment flow or dimensions",L"Sizing configuration"};
    Phase phase=Phase::Hidden;
    std::array<Check,4> checks{};
    CString explanation;
    bool Visible() const {return phase!=Phase::Hidden;}
    bool Running() const {return phase==Phase::Running;}
};
