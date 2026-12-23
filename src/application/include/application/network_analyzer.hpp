#pragma once
#include "application/duct_network.hpp"
#include "application/network_analysis_config.hpp"
#include <functional>

namespace dsd::application {
struct NetworkAnalysisIssue {
    std::string item_id;
    std::string message;
};

struct NetworkAnalysisResult {
    std::vector<NetworkAnalysisIssue> issues;

    [[nodiscard]] bool ok() const noexcept {
        return issues.empty();
    }
};
enum class NetworkAnalysisCheck {
    DuctSegments,
    RootSegment,
    Topology,
    TerminalCoverage,
    SegmentInputs,
    Elevations,
    MinimumLength,
    ElevationTransitions,
    TerminalNeckDimensions,
    TerminalElevationClearance,
    // Reported by application registration preflight, after the preliminary checks.
    RegistrationReadiness,
    Count
};
enum class NetworkAnalysisCheckState { Checking, Passed, Failed, NotRun };
using NetworkAnalysisObserver = std::function<void(NetworkAnalysisCheck, NetworkAnalysisCheckState)>;

class NetworkAnalyzer {
public:
    explicit NetworkAnalyzer(NetworkAnalysisConfig config = {});
    [[nodiscard]] NetworkAnalysisResult analyze(const DuctNetwork &network,
                                                const NetworkAnalysisObserver &observer = {}) const;

private:
    NetworkAnalysisConfig config_;
};

// Complete terminal flows take priority; otherwise use the root's positive flow.
[[nodiscard]] double network_total_flow(const DuctNetwork &network);
} // namespace dsd::application
