#pragma once
#include "application/duct_network.hpp"
#include <functional>

namespace dsd::application {
struct NetworkAnalysisIssue {
    std::string item_id;
    std::string message;
};
struct NetworkAnalysisResult {
    std::vector<NetworkAnalysisIssue> issues;
    [[nodiscard]] bool ok() const noexcept { return issues.empty(); }
};
// Optional observation only: validation rules and result data remain unchanged.
enum class NetworkAnalysisCheck { DuctSegments, RootSegment, SegmentInputs };
enum class NetworkAnalysisCheckState { Checking, Passed, Failed };
using NetworkAnalysisObserver=std::function<void(NetworkAnalysisCheck,NetworkAnalysisCheckState)>;
class NetworkAnalyzer {
  public:
    [[nodiscard]] NetworkAnalysisResult analyze(const DuctNetwork& network, const NetworkAnalysisObserver& observer={}) const;
};
// Total flow is the root segment's positive flow; dimensions alone imply zero.
[[nodiscard]] double network_total_flow(const DuctNetwork& network);
} // namespace dsd::application
