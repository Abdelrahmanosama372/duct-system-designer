#pragma once
#include "application/duct_network.hpp"
#include "application/network_analysis_config.hpp"
#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dsd::application {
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

enum class NetworkDiagnosticSeverity { Error, Warning };
enum class NetworkDiagnosticStage { Inputs, Topology, Sizing, FittingPlacement, ModelReadiness };

namespace NetworkDiagnosticCodes {
inline constexpr char ValidationFailed[] = "analysis.validation.failed";
inline constexpr char IdentityRequired[] = "network.identity.required";
inline constexpr char NameLocked[] = "network.name.locked";
inline constexpr char NameDuplicate[] = "network.name.duplicate";
inline constexpr char LevelsInvalid[] = "network.levels.invalid";
inline constexpr char SegmentsMissing[] = "network.segments.missing";
inline constexpr char RootInvalid[] = "network.root.invalid";
inline constexpr char TopologyInvalid[] = "network.topology.invalid";
inline constexpr char TerminalCoverage[] = "duct.terminal.missing";
inline constexpr char TerminalFlow[] = "terminal.flow.invalid";
inline constexpr char FlowsUnresolved[] = "network.flows.unresolved";
inline constexpr char DuctInputs[] = "duct.inputs.invalid";
inline constexpr char DuctSizing[] = "duct.sizing.failed";
inline constexpr char DuctElevation[] = "duct.elevation.invalid";
inline constexpr char DuctLength[] = "duct.length.insufficient";
inline constexpr char ElevationTransition[] = "duct.elevation_transition.invalid";
inline constexpr char NeckWidth[] = "terminal.neck_width.invalid";
inline constexpr char NeckHeight[] = "terminal.neck_height.invalid";
inline constexpr char TerminalElevation[] = "terminal.elevation.invalid";
inline constexpr char TerminalClearance[] = "terminal.clearance.insufficient";
inline constexpr char SizingMinimum[] = "network.sizing.minimum.invalid";
inline constexpr char SizingMaximum[] = "network.sizing.maximum.invalid";
inline constexpr char SizingIncrement[] = "network.sizing.increment.invalid";
inline constexpr char SizingAspect[] = "network.sizing.aspect.invalid";
inline constexpr char SizingRoughness[] = "network.sizing.roughness.invalid";
inline constexpr char SizingVelocity[] = "network.sizing.velocity.invalid";
inline constexpr char SizingHeadLoss[] = "network.sizing.head_loss.invalid";
inline constexpr char SizingConfiguration[] = "network.sizing.invalid";
inline constexpr char ModelBuild[] = "network.model.failed";
} // namespace NetworkDiagnosticCodes

struct NetworkAnalysisIssue {
    std::string item_id;
    std::string message;
    std::string code = NetworkDiagnosticCodes::ValidationFailed;
    NetworkDiagnosticSeverity severity = NetworkDiagnosticSeverity::Error;
    NetworkDiagnosticStage stage = NetworkDiagnosticStage::Inputs;
    std::vector<std::string> related_item_ids;
    // Numeric context includes units in its keys, e.g. source_length_mm.
    std::map<std::string, double> details;
};

struct NetworkAnalysisCheckOutcome {
    NetworkAnalysisCheckState state = NetworkAnalysisCheckState::NotRun;
    std::string reason = "Not evaluated because required prerequisites are unavailable";
};

struct NetworkAnalysisSkippedCheck {
    NetworkAnalysisCheck check;
    std::string item_id;
    std::string reason;
};

struct NetworkAnalysisResult {
    std::vector<NetworkAnalysisIssue> issues;
    std::array<NetworkAnalysisCheckOutcome, static_cast<std::size_t>(NetworkAnalysisCheck::Count)> checks{};
    std::vector<NetworkAnalysisSkippedCheck> skipped_checks;

    [[nodiscard]] bool ok() const noexcept {
        return std::none_of(issues.begin(), issues.end(),
                            [](const auto &issue) { return issue.severity == NetworkDiagnosticSeverity::Error; });
    }

    void add_issue(NetworkAnalysisIssue issue) {
        if (std::none_of(issues.begin(), issues.end(), [&](const auto &existing) {
                return existing.item_id == issue.item_id && existing.code == issue.code &&
                       existing.message == issue.message && existing.related_item_ids == issue.related_item_ids;
            }))
            issues.push_back(std::move(issue));
    }

    void record_check(NetworkAnalysisCheck check, NetworkAnalysisCheckState state, std::string reason = {}) {
        checks[static_cast<std::size_t>(check)] = {state, std::move(reason)};
    }

    void skip(NetworkAnalysisCheck check, const std::string &id, std::string reason) {
        skipped_checks.push_back({check, id, std::move(reason)});
    }
};

// Input checks that remain safe even when levels or topology are invalid.
[[nodiscard]] NetworkAnalysisResult analyze_network_metadata(const DuctNetwork &network);

class NetworkAnalyzer {
public:
    explicit NetworkAnalyzer(NetworkAnalysisConfig config = {});
    [[nodiscard]] NetworkAnalysisResult analyze(const DuctNetwork &network,
                                                const NetworkAnalysisObserver &observer = {},
                                                bool sizing_available = true) const;

private:
    NetworkAnalysisConfig config_;
};

[[nodiscard]] double network_total_flow(const DuctNetwork &network);
} // namespace dsd::application
