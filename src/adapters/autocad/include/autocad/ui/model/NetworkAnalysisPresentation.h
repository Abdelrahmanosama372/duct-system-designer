#pragma once
#include "application/network_analyzer.hpp"
#include "autocad/ui/platform/Mfc.h"
#include <array>

// Transient, per-drawing presentation state; never persisted as network/domain data.
struct NetworkAnalysisPresentation {
    enum class Phase { Hidden, Running, Passed, Failed, Outdated };
    enum class Check { Pending, Checking, Passed, Failed, NotRun };
    static constexpr const wchar_t *Labels[] = {L"Duct segments",
                                                L"Root segment",
                                                L"Network topology",
                                                L"Terminal coverage",
                                                L"Flow or dimensions",
                                                L"Duct elevations",
                                                L"Minimum duct length",
                                                L"Elevation transitions",
                                                L"Terminal neck dimensions",
                                                L"Terminal elevation clearance",
                                                L"Registration readiness",
                                                L"Sizing configuration"};
    static constexpr std::size_t SizingConfigurationIndex =
        static_cast<std::size_t>(dsd::application::NetworkAnalysisCheck::Count);
    static_assert(sizeof(Labels) / sizeof(Labels[0]) == SizingConfigurationIndex + 1);
    Phase phase = Phase::Hidden;
    std::array<Check, SizingConfigurationIndex + 1> checks{};
    CString explanation;

    bool Visible() const {
        return phase != Phase::Hidden;
    }

    bool Running() const {
        return phase == Phase::Running;
    }
};
