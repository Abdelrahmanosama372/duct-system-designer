#include "application/network_input_resolver.hpp"
#include "network_test_helpers.hpp"
#include "sizing/equal_friction.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <tuple>

namespace dsd::application::test {
namespace {
DuctNetwork consecutive(double first = 2000, double second = 2000, double turn = 0) {
    auto n = draft({path("A", {{0, 0}, {first, 0}}),
                    path("B", {{first, 0}, {first + second * std::cos(turn), second * std::sin(turn)}})});
    n.name = L"Analysis fixture";
    n.segmented_lines_infos = {
        {"DUCT-001",
         {{0, 0}, {first, 0}},
         {{"flow", "0"}, {"width", "400"}, {"height", "200"}, {"elevation", "3000"}, {"elevation_reference", "COD"}},
         {{"A", 0}}},
        {"DUCT-002",
         {{first, 0}, {first + second * std::cos(turn), second * std::sin(turn)}},
         {{"flow", "0"}, {"width", "400"}, {"height", "200"}, {"elevation", "3000"}, {"elevation_reference", "COD"}},
         {{"B", 0}}}};
    n.network_ids_tree.root_id = "DUCT-001";
    n.network_ids_tree.parents = {{"DUCT-001", {}}, {"DUCT-002", "DUCT-001"}, {"AT-001", "DUCT-002"}};
    n.air_terminal_blocks_infos = {{"AT-001",
                                    block("T", L"Terminal", n.segmented_lines_infos.back().raw_line.end),
                                    {{"flow", "0"}, {"elevation", "1000"}, {"width", "200"}, {"height", "150"}}}};
    return n;
}

bool has_issue(const NetworkAnalysisResult &result, const std::string &id, const std::string &text) {
    return std::any_of(result.issues.begin(), result.issues.end(), [&](const auto &issue) {
        return issue.item_id == id && issue.message.find(text) != std::string::npos;
    });
}

void elevation(DuctNetwork &n, std::size_t index, double value) {
    n.segmented_lines_infos[index].metadata["elevation"] = std::to_string(value);
}

TEST(TerminalNeckAnalysis, RequiresBothPositiveFiniteDimensionsForEveryEndAndInlineTerminal) {
    auto network = consecutive();
    network.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("INLINE", L"Other terminal", {2000, 0}),
         {{"flow", "0"}, {"elevation", "1000"}, {"width", "200.5"}, {"height", "150.25"}}});
    const auto original = network.air_terminal_blocks_infos;
    std::map<NetworkAnalysisCheck, NetworkAnalysisCheckState> states;
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(network, [&](auto check, auto state) { states[check] = state; }).ok());
    EXPECT_EQ(states.at(NetworkAnalysisCheck::TerminalNeckDimensions), NetworkAnalysisCheckState::Passed);
    for (std::size_t i = 0; i < original.size(); ++i) {
        EXPECT_EQ(network.air_terminal_blocks_infos[i].metadata, original[i].metadata);
        for (const auto *key : {"width", "height"}) {
            for (const auto *value : {"", "none", "AC", "0", "-1", "nan", "inf", "200mm"}) {
                SCOPED_TRACE(original[i].id + " " + key + "=" + value);
                auto invalid = network;
                invalid.air_terminal_blocks_infos[i].metadata[key] = value;
                const auto result =
                    NetworkAnalyzer{}.analyze(invalid, [&](auto check, auto state) { states[check] = state; });
                ASSERT_EQ(result.issues.size(), 1);
                EXPECT_TRUE(has_issue(result, original[i].id, "air-terminal neck"));
                EXPECT_EQ(states.at(NetworkAnalysisCheck::TerminalNeckDimensions), NetworkAnalysisCheckState::Failed);
            }
            auto missing = network;
            missing.air_terminal_blocks_infos[i].metadata.erase(key);
            EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(missing), original[i].id, "air-terminal neck"));
        }
    }
}

TEST(TerminalNeckAnalysis, RegistrationIsBlockedUntilNeckDimensionsAreProvided) {
    auto network = consecutive();
    network.air_terminal_blocks_infos[0].metadata.erase("width");
    network.air_terminal_blocks_infos[0].metadata.erase("height");
    DsdApplication application;
    EXPECT_THROW(application.register_network(network), std::invalid_argument);
    EXPECT_TRUE(application.registered_networks().empty());
    network.air_terminal_blocks_infos[0].metadata["width"] = "200";
    network.air_terminal_blocks_infos[0].metadata["height"] = "150";
    EXPECT_NO_THROW(application.register_network(network));
    ASSERT_EQ(application.registered_networks().size(), 1);
    EXPECT_EQ(application.registered_network(network.id).air_terminal_blocks_infos[0].metadata,
              network.air_terminal_blocks_infos[0].metadata);
}

TEST(NetworkAnalysisRules, TerminalCoverageIsMandatoryEvenWithExplicitFlowsAndDimensions) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.air_terminal_blocks_infos.clear();
    for (auto &segment : n.segmented_lines_infos)
        segment.metadata["flow"] = "500";
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-002", "must end at an air terminal"));
}

TEST(NetworkAnalysisRules, APositiveInlineTerminalDoesNotCoverAnUnterminatedLeaf) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.air_terminal_blocks_infos[0].raw_block.insertion = {2000, 0};
    n.air_terminal_blocks_infos[0].metadata["flow"] = "500";
    // A further connection keeps this a genuine uncovered branch, rather than
    // a terminal-connected dangling extension eligible for automatic exclusion.
    n.segmented_lines_infos.push_back(
        {"DUCT-003", {{4000, 0}, {4000, 2000}}, n.segmented_lines_infos.back().metadata, {{"C", 0}}});
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-003", "must end at an air terminal"));
}

TEST(NetworkAnalysisRules, ManualModeAllowsIncompleteTerminalFlowsWhenEverySegmentHasSizingInputs) {
    for (const auto *value : {"0", "-1", "nan", "inf", "none", ""}) {
        auto n = consecutive();
        n.air_terminal_blocks_infos[0].metadata["flow"] = value;
        EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok()) << value;
    }
}

TEST(NetworkAnalysisRules, ManualModeRejectsSegmentsWithoutFlowOrDimensions) {
    auto n = consecutive();
    n.segmented_lines_infos[0].metadata["width"] = "AC";
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "Provide positive flow"));
}

TEST(NetworkAnalysisRules, TerminalFlowsOverrideSegmentFlowsWithoutChangingTheDraftAndGenerateSuccessfully) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    for (auto &segment : n.segmented_lines_infos) {
        segment.metadata["width"] = segment.metadata["height"] = "AC";
        segment.metadata["flow"] = "0";
    }
    n.air_terminal_blocks_infos[0].metadata["flow"] = "500";
    const auto before = n.segmented_lines_infos[0].metadata;
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    EXPECT_EQ(n.segmented_lines_infos[0].metadata, before);
    EXPECT_DOUBLE_EQ(network_total_flow(n), 500);
    DsdApplication app;
    app.register_network(n);
    const auto generated = app.prepare_network_generation(n.id, {150, 300, 1.5});
    EXPECT_DOUBLE_EQ(generated.topology.ducts[0].flow, 500);
    EXPECT_DOUBLE_EQ(generated.topology.ducts[1].flow, 500);
    EXPECT_EQ(app.registered_network(n.id).segmented_lines_infos[0].metadata, before);
    n.segmented_lines_infos[0].metadata["flow"] = "900";
    n.segmented_lines_infos[1].metadata["flow"] = "1";
    EXPECT_DOUBLE_EQ(network_total_flow(n), 500);
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
}

TEST(NetworkInputResolution, SumsBranchAndInlineTerminalDemandsExactlyOnceTowardTheRoot) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.segmented_lines_infos.push_back(
        {"DUCT-003", {{2000, 0}, {2000, 2000}}, n.segmented_lines_infos[0].metadata, {{"C", 0}}});
    n.air_terminal_blocks_infos[0].metadata["flow"] = "200";
    n.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("T2", L"Terminal", {2000, 2000}),
         {{"flow", "300"}, {"elevation", "1000"}, {"width", "200"}, {"height", "150"}}});
    n.air_terminal_blocks_infos.push_back(
        {"AT-003",
         block("T3", L"Terminal", {2000, 0}),
         {{"flow", "50"}, {"elevation", "1000"}, {"width", "200"}, {"height", "150"}}});
    auto topology = TopologyAnalyzer{}.analyze(n);
    ASSERT_TRUE(NetworkInputResolver{}.resolve_terminal_flows(topology));
    EXPECT_DOUBLE_EQ(topology.ducts[0].flow, 550);
    EXPECT_DOUBLE_EQ(topology.ducts[1].flow, 200);
    EXPECT_DOUBLE_EQ(topology.ducts[2].flow, 300);
    EXPECT_DOUBLE_EQ(network_total_flow(n), 550);
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    n.air_terminal_blocks_infos[1].metadata["flow"] = "0";
    topology = TopologyAnalyzer{}.analyze(n);
    topology.ducts[0].flow = 123;
    EXPECT_FALSE(NetworkInputResolver{}.resolve_terminal_flows(topology));
    EXPECT_DOUBLE_EQ(topology.ducts[0].flow, 123);
}

TEST(NetworkAnalysisRules, MissingZeroNegativeNonfiniteAndMalformedElevationsFail) {
    for (const auto *value : {"0", "-1", "nan", "inf", "3000mm", ""}) {
        auto n = consecutive();
        n.segmented_lines_infos[0].metadata["elevation"] = value;
        EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "positive finite elevation")) << value;
    }
    auto n = consecutive();
    n.segmented_lines_infos[0].metadata.erase("elevation");
    EXPECT_FALSE(NetworkAnalyzer{}.analyze(n).ok());
    n = consecutive();
    n.segmented_lines_infos[0].metadata["elevation_reference"] = "TOP";
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "reference"));
}

TEST(NetworkAnalysisRules, ConvertsAutomaticBODUsingTheTemporarilySizedHeight) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.air_terminal_blocks_infos[0].metadata["flow"] = "500";
    for (auto &segment : n.segmented_lines_infos) {
        segment.metadata["width"] = segment.metadata["height"] = "AC";
    }
    NetworkInputResolver resolver;
    auto topology = TopologyAnalyzer{}.analyze(n);
    ASSERT_TRUE(resolver.resolve_terminal_flows(topology));
    const sizing::EqualFrictionDuctSizer sizer(NetworkAnalysisConfig{}.sizing.to_sizer_config());
    const auto dimensions = resolver.resolve_dimensions(topology.ducts[0], sizer);
    n.segmented_lines_infos[0].metadata["elevation_reference"] = "BOD";
    elevation(n, 0, 3000 - dimensions.height / 2);
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    EXPECT_EQ(n.segmented_lines_infos[0].metadata.at("width"), "AC");
}

TEST(NetworkAnalysisRules, BODIsConvertedToCODBeforeComparingAdjacentDucts) {
    auto n = consecutive();
    n.segmented_lines_infos[0].metadata["elevation_reference"] = "BOD";
    n.segmented_lines_infos[0].metadata["elevation"] = "2900";
    n.segmented_lines_infos[0].metadata["flow"] = "100";
    n.segmented_lines_infos[1].metadata["flow"] = "200";
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    EXPECT_EQ(n.segmented_lines_infos[0].metadata.at("elevation"), "2900");
    elevation(n, 0, 3000);
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "matching flows"));
}

TEST(NetworkAnalysisRules, MinimumLengthUsesReconstructedXYAndAllowsTheBoundaryWithinTolerance) {
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(consecutive(400, 400)).ok());
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(consecutive(400 - 0.5e-6, 400)).ok());
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(consecutive(399.9, 2000)), "DUCT-001", "shorter"));
    auto n = consecutive(399, 2000);
    n.segmented_lines_infos[0].raw_line.start.z = -10000;
    n.segmented_lines_infos[0].raw_line.end.z = 10000;
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "shorter"));
}

TEST(NetworkAnalysisRules, DifferentCODRejectsDifferentKnownFlowsEvenWhenTheEnvelopeFits) {
    auto n = consecutive();
    elevation(n, 1, 5000);
    n.segmented_lines_infos[0].metadata["flow"] = "100";
    n.segmented_lines_infos[1].metadata["flow"] = "200";
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "matching flows"));
    n.segmented_lines_infos[1].metadata["flow"] = "100.0000001";
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
}

TEST(NetworkAnalysisRules, DifferentDimensionsRejectElevationChangesWithEqualOrUnavailableFlows) {
    for (const auto *flow : {"0", "100"}) {
        auto n = consecutive();
        elevation(n, 1, 5000);
        for (auto &segment : n.segmented_lines_infos)
            segment.metadata["flow"] = flow;
        n.segmented_lines_infos[1].metadata["width"] = "450";
        EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "DUCT-001", "matching duct dimensions"));
    }
    auto n = consecutive();
    elevation(n, 1, 5000);
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    n.segmented_lines_infos[0].metadata["flow"] = "100";
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
}

class OffsetEnvelopeTest : public ::testing::TestWithParam<std::tuple<double, double, double>> {};

TEST_P(OffsetEnvelopeTest, ChecksMinimumVerticalAndBothHalfHorizontalRequirements) {
    NetworkAnalysisConfig config;
    const auto [degrees, vertical, half_horizontal] = GetParam();
    config.offset_angles_degrees = {degrees};
    const auto make = [&](double a, double b, double rise) {
        auto n = consecutive(a, b);
        for (auto &segment : n.segmented_lines_infos) {
            segment.metadata["width"] = "800";
            segment.metadata["height"] = "400";
        }
        elevation(n, 1, 3000 + rise);
        return n;
    };
    const NetworkAnalyzer analyzer(config);
    EXPECT_TRUE(analyzer.analyze(make(half_horizontal, half_horizontal, vertical)).ok());
    EXPECT_FALSE(analyzer.analyze(make(half_horizontal, half_horizontal, vertical - 0.01)).ok());
    EXPECT_FALSE(analyzer.analyze(make(half_horizontal - 0.01, 2000, vertical)).ok());
    EXPECT_FALSE(analyzer.analyze(make(2000, half_horizontal - 0.01, vertical)).ok());
    EXPECT_TRUE(analyzer.analyze(make(half_horizontal, half_horizontal, vertical + 10000)).ok());
    // A descent is checked using the magnitude of the COD difference.
    auto descent = make(half_horizontal, half_horizontal, vertical);
    descent.segmented_lines_infos[0].metadata.swap(descent.segmented_lines_infos[1].metadata);
    EXPECT_TRUE(analyzer.analyze(descent).ok());
}

// Independently evaluated boundaries for W=800, H=400, R=W, straight length=400.
INSTANTIATE_TEST_SUITE_P(SupportedAngles, OffsetEnvelopeTest,
                         ::testing::Values(std::tuple{30., 467.9491924311228, 673.2050807568877},
                                           std::tuple{45., 868.6291501015239, 848.528137423857},
                                           std::tuple{90., 2400., 1000.}));

TEST(NetworkAnalysisRules, TriesEverySupportedAngleAndChecksConnectionsThatTurnInXY) {
    auto n = consecutive(2000, 2000, std::numbers::pi / 2);
    elevation(n, 1, 3400);
    NetworkAnalysisConfig only90;
    only90.offset_angles_degrees = {90};
    EXPECT_FALSE(NetworkAnalyzer(only90).analyze(n).ok());
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
}

TEST(NetworkAnalysisRules, BranchConnectionsAreCheckedUsingTheirResolvedFlows) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.segmented_lines_infos.push_back(
        {"DUCT-003", {{2000, 0}, {2000, 2000}}, n.segmented_lines_infos[0].metadata, {{"C", 0}}});
    n.air_terminal_blocks_infos[0].metadata["flow"] = "200";
    n.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("T2", L"Terminal", {2000, 2000}),
         {{"flow", "300"}, {"elevation", "1000"}, {"width", "200"}, {"height", "150"}}});
    elevation(n, 2, 5000);
    const auto result = NetworkAnalyzer{}.analyze(n);
    ASSERT_EQ(result.issues.size(), 1);
    EXPECT_TRUE(has_issue(result, "DUCT-001", "DUCT-003: different COD elevations require matching flows"));
}

TEST(NetworkAnalysisRules, ReportsMissingDependenciesWithoutInventingOffsetFailures) {
    auto n = consecutive();
    n.segmented_lines_infos[0].metadata["height"] = "AC";
    std::map<NetworkAnalysisCheck, NetworkAnalysisCheckState> states;
    const auto result = NetworkAnalyzer{}.analyze(n, [&](auto check, auto state) { states[check] = state; });
    EXPECT_FALSE(result.ok());
    EXPECT_EQ(states.at(NetworkAnalysisCheck::SegmentInputs), NetworkAnalysisCheckState::Failed);
    EXPECT_EQ(states.at(NetworkAnalysisCheck::ElevationTransitions), NetworkAnalysisCheckState::NotRun);
    EXPECT_EQ(result.issues.size(), 1);
}

TEST(NetworkAnalysisRules, ConfigurationIsAdjustableAndValidatedAtConstruction) {
    NetworkAnalysisConfig config;
    config.minimum_segment_length_mm = 500;
    EXPECT_FALSE(NetworkAnalyzer(config).analyze(consecutive(400, 2000)).ok());
    config.minimum_segment_length_mm = 400;
    config.offset_angles_degrees.clear();
    EXPECT_THROW((void)NetworkAnalyzer(config), std::invalid_argument);
    config.offset_angles_degrees = {180};
    EXPECT_THROW((void)NetworkAnalyzer(config), std::invalid_argument);
}

TEST(TerminalElevationAnalysis, RequiresPositiveNeckElevationEvenWithExplicitDuctDimensions) {
    for (const auto *value : {"0", "-1", "nan", "inf", "", "1000mm"}) {
        auto n = consecutive();
        n.air_terminal_blocks_infos[0].metadata["elevation"] = value;
        EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "AT-001", "positive finite")) << value;
    }
    auto n = consecutive();
    n.air_terminal_blocks_infos[0].metadata.erase("elevation");
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "AT-001", "positive finite"));
}

TEST(TerminalElevationAnalysis, UsesDuctBODAndWidthWithEqualityAndNumericalTolerance) {
    auto n = consecutive();
    auto &terminal = n.air_terminal_blocks_infos[0].metadata;
    terminal["width"] = "100";
    terminal["height"] = "100";
    // COD 3000 - H/2 100 - neck 2100 = R 400 + straight length 400.
    terminal["elevation"] = "2100";
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    terminal["elevation"] = "2100.0000005";
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    terminal["elevation"] = "2100.01";
    EXPECT_TRUE(has_issue(NetworkAnalyzer{}.analyze(n), "AT-001", "DUCT-002"));
    terminal["elevation"] = "3100";
    EXPECT_FALSE(NetworkAnalyzer{}.analyze(n).ok());
    terminal["elevation"] = "2100";
    n.segmented_lines_infos[1].metadata["elevation"] = "2900";
    n.segmented_lines_infos[1].metadata["elevation_reference"] = "BOD";
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
}

TEST(TerminalElevationAnalysis, ChecksInlineTerminalsUsingTheirOwnUpstreamDuctDimensions) {
    auto n = consecutive();
    n.segmented_lines_infos[0].metadata["width"] = "500";
    n.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("INLINE", L"Terminal", {2000, 0}),
         {{"flow", "0"}, {"elevation", "2000"}, {"width", "200"}, {"height", "150"}}});
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    n.air_terminal_blocks_infos[1].metadata["elevation"] = "2100";
    const auto result = NetworkAnalyzer{}.analyze(n);
    ASSERT_EQ(result.issues.size(), 1);
    EXPECT_TRUE(has_issue(result, "AT-002", "DUCT-001"));
}

TEST(TerminalElevationAnalysis, UsesTemporarySizingAndTheConfiguredRadiusAndStraightLength) {
    auto n = consecutive();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.air_terminal_blocks_infos[0].metadata["flow"] = "500";
    for (auto &segment : n.segmented_lines_infos)
        segment.metadata["width"] = segment.metadata["height"] = "AC";
    NetworkInputResolver resolver;
    auto topology = TopologyAnalyzer{}.analyze(n);
    ASSERT_TRUE(resolver.resolve_terminal_flows(topology));
    const sizing::EqualFrictionDuctSizer sizer(NetworkAnalysisConfig{}.sizing.to_sizer_config());
    const auto dimensions = resolver.resolve_dimensions(topology.ducts[0], sizer);
    n.air_terminal_blocks_infos[0].metadata["elevation"] =
        std::to_string(3000 - dimensions.height / 2 - dimensions.width - 400);
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    NetworkAnalysisConfig config;
    config.inside_radius_width_ratio = 1.1;
    EXPECT_FALSE(NetworkAnalyzer(config).analyze(n).ok());
    config.inside_radius_width_ratio = 1;
    config.minimum_offset_straight_length_mm = 401;
    EXPECT_FALSE(NetworkAnalyzer(config).analyze(n).ok());
}

TEST(NetworkStructuredDiagnostics, TopologyFailureDoesNotHideIndependentMetadataErrors) {
    auto network = consecutive();
    network.network_ids_tree.root_id = "missing";
    network.segmented_lines_infos[0].metadata["elevation"] = "0";
    network.air_terminal_blocks_infos[0].metadata.erase("width");
    network.air_terminal_blocks_infos[0].metadata.erase("height");
    const auto result = NetworkAnalyzer{}.analyze(network);
    for (const auto *code : {NetworkDiagnosticCodes::RootInvalid, NetworkDiagnosticCodes::DuctElevation,
                             NetworkDiagnosticCodes::NeckWidth, NetworkDiagnosticCodes::NeckHeight})
        EXPECT_TRUE(std::any_of(result.issues.begin(), result.issues.end(), [&](const auto &i) {
            return i.code == code;
        })) << code;
    const auto &skipped = result.checks[static_cast<std::size_t>(NetworkAnalysisCheck::MinimumLength)];
    EXPECT_EQ(skipped.state, NetworkAnalysisCheckState::NotRun);
    EXPECT_FALSE(skipped.reason.empty());
}

TEST(NetworkStructuredDiagnostics, InvalidTerminalFlowsAreReportedForEachTerminalWithoutSizingCascades) {
    auto network = consecutive();
    network.flow_source = NetworkFlowSource::AirTerminals;
    network.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("INLINE", L"Terminal", {2000, 0}),
         {{"flow", "0"}, {"elevation", "1000"}, {"width", "200"}, {"height", "150"}}});
    for (auto &segment : network.segmented_lines_infos)
        segment.metadata["width"] = segment.metadata["height"] = "AC";
    const auto result = NetworkAnalyzer{}.analyze(network);
    ASSERT_EQ(result.issues.size(), 2);
    EXPECT_EQ(result.issues[0].code, NetworkDiagnosticCodes::TerminalFlow);
    EXPECT_EQ(result.issues[1].code, NetworkDiagnosticCodes::TerminalFlow);
    EXPECT_NE(result.issues[0].item_id, result.issues[1].item_id);
    EXPECT_FALSE(result.skipped_checks.empty());
    for (const auto &skip : result.skipped_checks) {
        EXPECT_FALSE(skip.item_id.empty());
        EXPECT_FALSE(skip.reason.empty());
    }
}

TEST(NetworkStructuredDiagnostics, RelatedElementsAndClearanceValuesRemainStructured) {
    auto network = consecutive();
    network.air_terminal_blocks_infos[0].metadata["elevation"] = "2900";
    const auto result = NetworkAnalyzer{}.analyze(network);
    const auto issue = std::find_if(result.issues.begin(), result.issues.end(),
                                    [](const auto &i) { return i.code == NetworkDiagnosticCodes::TerminalClearance; });
    ASSERT_NE(issue, result.issues.end());
    EXPECT_EQ(issue->item_id, "AT-001");
    EXPECT_EQ(issue->related_item_ids, std::vector<std::string>{"DUCT-002"});
    EXPECT_LT(issue->details.at("available_clearance_mm"), issue->details.at("required_clearance_mm"));
}

TEST(NetworkStructuredDiagnostics, BodConversionRecordsItsMissingHeightDependency) {
    auto network = consecutive();
    network.segmented_lines_infos[0].metadata["width"] = "AC";
    network.segmented_lines_infos[0].metadata["height"] = "AC";
    network.segmented_lines_infos[0].metadata["elevation_reference"] = "BOD";
    const auto result = NetworkAnalyzer{}.analyze(network);
    const auto &outcome = result.checks[static_cast<std::size_t>(NetworkAnalysisCheck::Elevations)];
    EXPECT_EQ(outcome.state, NetworkAnalysisCheckState::NotRun);
    EXPECT_TRUE(std::any_of(result.skipped_checks.begin(), result.skipped_checks.end(), [](const auto &skip) {
        return skip.check == NetworkAnalysisCheck::Elevations && skip.item_id == "DUCT-001" && !skip.reason.empty();
    }));
    EXPECT_FALSE(std::any_of(result.issues.begin(), result.issues.end(),
                             [](const auto &issue) { return issue.code == NetworkDiagnosticCodes::DuctElevation; }));
}
} // namespace
} // namespace dsd::application::test
