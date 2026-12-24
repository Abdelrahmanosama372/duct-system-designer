#include "application/network_input_resolver.hpp"
#include "application/network_model_builder.hpp"
#include "application/network_properties.hpp"
#include "multi_level_test_helpers.hpp"

namespace dsd::application::test {
namespace {
DuctNetwork terminal_extension(double length) {
    auto network = draft({path("SOURCE", {{0, 0}, {4000 + length, 0}})});
    network.name = L"Terminal extension";
    network.flow_source = NetworkFlowSource::AirTerminals;
    network.air_terminal_block_names = {L"Terminal"};
    return DsdApplication{}.prepare_network(network, {block("T", L"Terminal", {4000, 0})});
}

TEST(TerminalDanglingDuctTest, ExcludesExtensionsWithoutAnyLengthThreshold) {
    for (double length : {10., 100., 150., 3000., 20000.}) {
        SCOPED_TRACE(length);
        const auto network = terminal_extension(length);
        ASSERT_EQ(network.segmented_lines_infos.size(), 2); // Original candidates keep their IDs/sources.
        const auto topology = TopologyAnalyzer{}.analyze(network);
        ASSERT_EQ(topology.ducts.size(), 1);
        ASSERT_EQ(topology.exclusions.size(), 1);
        EXPECT_EQ(topology.exclusions.front().item_id, network.segmented_lines_infos.back().id);
        EXPECT_EQ(topology.exclusions.front().reason, "TerminalConnectedDanglingDuct");
        EXPECT_EQ(topology.exclusions.front().terminal_id, network.air_terminal_blocks_infos.front().id);
        EXPECT_TRUE(topology.air_terminals.front().at_duct_end);
        EXPECT_DOUBLE_EQ(topology.ducts.front().line.length(), 4000);
        EXPECT_EQ(network.segmented_lines_vis_rectangles.size(), 1);
        EXPECT_FALSE(network.network_ids_tree.parents.contains(topology.exclusions.front().item_id));
    }
}

TEST(TerminalDanglingDuctTest, KeepsNormalFeedingAndDuctToDuctConnections) {
    auto network = draft({path("ROOT", {{0, 0}, {2000, 0}}), path("MIDDLE", {{2000, 0}, {2000, 2000}}),
                          path("END", {{2000, 2000}, {4000, 2000}})});
    network.air_terminal_block_names = {L"Terminal"};
    network = DsdApplication{}.prepare_network(network, {block("T", L"Terminal", {4000, 2000})});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    ASSERT_EQ(topology.ducts.size(), 3);
    EXPECT_TRUE(topology.exclusions.empty());
    EXPECT_EQ(topology.ducts[1].parent, 0);
    EXPECT_EQ(topology.ducts[1].children, (std::vector<std::size_t>{2}));
    EXPECT_EQ(topology.air_terminals.front().upstream_duct, 2);
}

TEST(TerminalDanglingDuctTest, KeepsTheRootFeedingASingleTerminal) {
    const auto network = terminal_extension(0);
    const auto topology = TopologyAnalyzer{}.analyze(network);
    ASSERT_EQ(topology.ducts.size(), 1);
    EXPECT_TRUE(topology.exclusions.empty());
    EXPECT_TRUE(topology.air_terminals.front().at_duct_end);
}

TEST(TerminalDanglingDuctTest, DoesNotExcludeAnUncoveredBranchWithoutATerminalConnection) {
    auto network = draft({path("ROOT", {{0, 0}, {4000, 0}}), path("BRANCH", {{2000, 0}, {2000, 2000}})});
    network.air_terminal_block_names = {L"Terminal"};
    network = DsdApplication{}.prepare_network(network, {block("T", L"Terminal", {4000, 0})});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    EXPECT_EQ(topology.ducts.size(), 3);
    EXPECT_TRUE(topology.exclusions.empty());
    network.flow_source = NetworkFlowSource::AirTerminals;
    const auto analysis = NetworkAnalyzer{}.analyze(network);
    EXPECT_TRUE(std::any_of(analysis.issues.begin(), analysis.issues.end(),
                            [](const auto &issue) { return issue.code == NetworkDiagnosticCodes::TerminalCoverage; }));
}

TEST(TerminalDanglingDuctTest, KeepsMultipleLegitimateConnectionsAtTheTerminalJunction) {
    auto network = draft({path("ROOT", {{0, 0}, {6000, 0}}), path("BRANCH", {{4000, 0}, {4000, 2000}})});
    network.air_terminal_block_names = {L"Terminal"};
    network = DsdApplication{}.prepare_network(
        network, {block("INLINE", L"Terminal", {4000, 0}), block("END", L"Terminal", {4000, 2000})});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    EXPECT_EQ(topology.ducts.size(), 3);
    EXPECT_TRUE(topology.exclusions.empty());
}

TEST(TerminalDanglingDuctTest, DamperConnectionsAreNotFreeEndpointsOrTerminalOnlyJunctions) {
    for (auto location : {geometry::Point{6000, 0}, geometry::Point{4000, 0}}) {
        auto network = draft({path("ROOT", {{0, 0}, {6000, 0}})});
        network.air_terminal_block_names = {L"Terminal"};
        network.damper_block_name = L"Damper";
        network = DsdApplication{}.prepare_network(
            network, {block("T", L"Terminal", {4000, 0}), block("D", L"Damper", location)});
        const auto topology = TopologyAnalyzer{}.analyze(network);
        EXPECT_EQ(topology.ducts.size(), 2);
        EXPECT_TRUE(topology.exclusions.empty());
    }
}

TEST(TerminalDanglingDuctTest, DoesNotUseBlockBoundsOrGeometricProximityAsTerminalConnectivity) {
    auto network = draft({path("ROOT", {{0, 0}, {6000, 0}})});
    network.air_terminal_block_names = {L"Terminal"};
    auto nearby = block("T", L"Terminal", {4000, 25});
    nearby.bounds = {{3900, -100}, {4100, 100}};
    network = DsdApplication{}.prepare_network(network, {nearby});
    EXPECT_TRUE(network.air_terminal_blocks_infos.empty());
    EXPECT_TRUE(TopologyAnalyzer{}.analyze(network).exclusions.empty());
}

TEST(TerminalDanglingDuctTest, PreservesAllSourceGeometryAndManualExclusionState) {
    auto network = terminal_extension(50);
    const auto original = network;
    const auto topology = TopologyAnalyzer{}.analyze(network);
    EXPECT_EQ(network.lines.size(), original.lines.size());
    EXPECT_EQ(network.lines.front().source_id, "SOURCE");
    EXPECT_DOUBLE_EQ(network.lines.front().vertices.back().x, 4050);
    EXPECT_DOUBLE_EQ(network.segmented_lines_infos.back().raw_line.length(), 50);
    EXPECT_TRUE(network.excluded_spans.empty());
    EXPECT_EQ(topology.exclusions.size(), 1);
    // Refresh must re-evaluate connectivity, rather than persisting a manual exclusion.
    const auto refreshed = DsdApplication{}.prepare_network(network, {block("T", L"Terminal", {4050, 0})});
    EXPECT_TRUE(TopologyAnalyzer{}.analyze(refreshed).exclusions.empty());
    EXPECT_DOUBLE_EQ(refreshed.segmented_lines_infos.front().raw_line.length(), 4050);
}

TEST(TerminalDanglingDuctTest, ReportsWarningAndBuildsWithoutRequiringInputsOnTheExcludedDuct) {
    auto network = terminal_extension(50);
    network.segmented_lines_infos.front().metadata = {
        {"flow", "0"}, {"width", "400"}, {"height", "200"}, {"elevation", "3000"}, {"elevation_reference", "COD"}};
    network.air_terminal_blocks_infos.front().metadata = {
        {"flow", "500"}, {"width", "200"}, {"height", "200"}, {"elevation", "1000"}, {"face_size", "350 x 350"}};
    const auto excluded_id = network.segmented_lines_infos.back().id;
    const auto flows = resolve_network_flows(network);
    EXPECT_TRUE(flows.complete());
    EXPECT_EQ(flows.root, 500);
    EXPECT_FALSE(flows.ducts.contains(excluded_id));
    EXPECT_EQ(read_network_item_metadata(network, NetworkItemType::Segment, excluded_id).at("flow"), "Excluded");
    DsdApplication app;
    const auto analysis = app.analyze_network(network);
    ASSERT_TRUE(analysis.ok());
    ASSERT_EQ(analysis.issues.size(), 1);
    const auto &warning = analysis.issues.front();
    EXPECT_EQ(warning.item_id, excluded_id);
    EXPECT_EQ(warning.code, "TerminalConnectedDanglingDuct");
    EXPECT_EQ(warning.severity, NetworkDiagnosticSeverity::Warning);
    EXPECT_EQ(warning.stage, NetworkDiagnosticStage::Topology);
    EXPECT_NO_THROW(app.register_network(network));
    const auto model = app.registered_network_record(network.id).model;
    ASSERT_TRUE(model);
    EXPECT_FALSE(model->item_components.contains(excluded_id));
    EXPECT_EQ(model->topology.exclusions.front().item_id, excluded_id);
    EXPECT_NO_THROW((void)app.create_visualization_texts(network, {true, true, false}));
    set_network_flow_source(network, NetworkFlowSource::ManualDuctFlows, true);
    EXPECT_EQ(network.segmented_lines_infos.front().metadata.at("flow"), "500");
    EXPECT_EQ(network.segmented_lines_infos.back().metadata.at("flow"), "0");
}

TEST(TerminalDanglingDuctTest, ManualBranchExclusionStillRemovesTheWholeSourceBranch) {
    auto network = draft({path("ROOT", {{0, 0}, {4000, 0}}), path("BRANCH", {{2000, 0}, {2000, 4000}})});
    network.air_terminal_block_names = {L"Terminal"};
    DsdApplication app;
    network = app.prepare_network(
        network, {block("END", L"Terminal", {4000, 0}), block("BRANCH-END", L"Terminal", {2000, 3500})});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    ASSERT_EQ(topology.exclusions.size(), 1);
    const auto branch = std::find_if(topology.ducts.begin(), topology.ducts.end(), [](const auto &duct) {
        return duct.line.start.x == 2000 && duct.line.end.x == 2000 && duct.line.start.y == 0;
    });
    ASSERT_NE(branch, topology.ducts.end());
    const auto result = app.exclude_network_branch(network, branch->id);
    EXPECT_NO_THROW((void)TopologyAnalyzer{}.analyze(result));
    EXPECT_EQ(result.segmented_lines_infos.size(), 1);
    EXPECT_EQ(result.air_terminal_blocks_infos.size(), 1);
    EXPECT_TRUE(std::none_of(result.lines.begin(), result.lines.end(),
                             [](const auto &source) { return source.source_id == "BRANCH"; }));
}

TEST(TerminalDanglingDuctTest, ManualExclusionElsewhereDoesNotRestoreAShortTerminalExtension) {
    auto network = draft({path("ROOT", {{0, 0}, {4050, 0}}), path("BRANCH", {{2000, 0}, {2000, 4000}})});
    network.air_terminal_block_names = {L"Terminal"};
    DsdApplication app;
    network = app.prepare_network(
        network, {block("END", L"Terminal", {4000, 0}), block("BRANCH-END", L"Terminal", {2000, 4000})});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    const auto branch = std::find_if(topology.ducts.begin(), topology.ducts.end(), [](const auto &duct) {
        return duct.line.start.x == 2000 && duct.line.end.x == 2000 && duct.line.start.y == 0;
    });
    ASSERT_NE(branch, topology.ducts.end());
    const auto result = app.exclude_network_branch(network, branch->id);
    const auto rebuilt = TopologyAnalyzer{}.analyze(result);
    ASSERT_EQ(rebuilt.exclusions.size(), 1);
    EXPECT_EQ(rebuilt.ducts.size(), 1);
    EXPECT_EQ(result.segmented_lines_vis_rectangles.size(), 1);
}

TEST(TerminalDanglingDuctTest, RetainedShortDuctsStillFailMinimumLengthValidation) {
    auto network = draft({path("ROOT", {{0, 0}, {50, 0}})});
    network.air_terminal_block_names = {L"Terminal"};
    EXPECT_THROW((void)DsdApplication{}.prepare_network(network, {block("T", L"Terminal", {50, 0})}),
                 std::invalid_argument);
}

TEST(TerminalDanglingDuctTest, HandlesExtensionsOnMultiLevelNetworksWithoutDroppingRisers) {
    auto network = two_level_network();
    network.flow_source = NetworkFlowSource::AirTerminals;
    network.lines.push_back(path("TAIL", {{8000, 0}, {7950, 0}}));
    network.segmented_lines_infos.push_back({"DUCT-004", {{8000, 0}, {7950, 0}}, {}, {{"TAIL", 0}}});
    network.multi_level->levels[1].item_ids.push_back("DUCT-004");
    const auto topology = TopologyAnalyzer{}.analyze(network);
    ASSERT_EQ(topology.exclusions.size(), 1);
    EXPECT_EQ(topology.exclusions.front().item_id, "DUCT-004");
    EXPECT_EQ(topology.ducts.size(), 3);
    EXPECT_TRUE(std::holds_alternative<VerticalDuctAxis>(topology.ducts[1].axis));
    EXPECT_TRUE(resolve_network_flows(network).complete());
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(network).ok());
}

TEST(TerminalDanglingDuctTest, RootPickKeepsTheFeedingSideAfterTerminalRecognition) {
    for (bool reverse : {false, true}) {
        for (double pick_x : {1000., 3000.}) {
            for (double tail : {10., 500., 20000.}) {
                SCOPED_TRACE(::testing::Message{} << "reverse=" << reverse << " pick=" << pick_x << " tail=" << tail);
                auto source = path("ROOT", {{0, 0}, {4000, 0}, {6000 + tail, 0}});
                if (reverse)
                    std::reverse(source.vertices.begin(), source.vertices.end());
                auto input = draft({source, path("BRANCH", {{4000, 0}, {4000, 2500}})});
                input.flow_source = NetworkFlowSource::AirTerminals;
                input.root_pick_point = geometry::Point{pick_x, 0};
                DsdApplication app;
                auto network = app.prepare_network(input, {});
                EXPECT_DOUBLE_EQ(TopologyAnalyzer{}.analyze(network).ducts.front().line.start.x, 0);
                network.air_terminal_block_names = {L"Terminal"};
                const std::vector<geometry::Block> blocks = {block("INLINE", L"Terminal", {2000, 0}),
                                                             block("RIGHT", L"Terminal", {6000, 0}),
                                                             block("TOP", L"Terminal", {4000, 2000})};
                network = app.prepare_network(network, blocks);
                const auto topology = TopologyAnalyzer{}.analyze(network);
                ASSERT_EQ(topology.exclusions.size(), 2);
                EXPECT_DOUBLE_EQ(topology.ducts.front().line.start.x, 0);
                EXPECT_EQ(network.network_ids_tree.root_id, topology.ducts.front().id);
                EXPECT_TRUE(std::all_of(topology.exclusions.begin(), topology.exclusions.end(), [&](const auto &item) {
                    const auto raw =
                        std::find_if(network.segmented_lines_infos.begin(), network.segmented_lines_infos.end(),
                                     [&](const auto &segment) { return segment.id == item.item_id; });
                    return raw != network.segmented_lines_infos.end() &&
                           ((raw->raw_line.start.x >= 6000 && raw->raw_line.end.x >= 6000) ||
                            (raw->raw_line.start.y >= 2000 && raw->raw_line.end.y >= 2000));
                }));
                for (auto &terminal : network.air_terminal_blocks_infos)
                    terminal.metadata["flow"] = "100";
                const auto flows = resolve_network_flows(network);
                EXPECT_TRUE(flows.complete());
                EXPECT_EQ(flows.root, 300);
                const auto refreshed = app.prepare_network(network, blocks);
                EXPECT_DOUBLE_EQ(TopologyAnalyzer{}.analyze(refreshed).ducts.front().line.start.x, 0);
                EXPECT_EQ(refreshed.root_pick_point->x, pick_x);
            }
        }
    }
}

TEST(TerminalDanglingDuctTest, RootPickOverridesReversedVertexOrderOnASingleStraightSource) {
    auto input = draft({path("ROOT", {{4050, 0}, {0, 0}})});
    input.root_pick_point = geometry::Point{1000, 0};
    input.air_terminal_block_names = {L"Terminal"};
    const auto network = DsdApplication{}.prepare_network(input, {block("END", L"Terminal", {4000, 0})});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    ASSERT_EQ(topology.ducts.size(), 1);
    ASSERT_EQ(topology.exclusions.size(), 1);
    EXPECT_DOUBLE_EQ(topology.ducts.front().line.start.x, 0);
    EXPECT_DOUBLE_EQ(topology.ducts.front().line.end.x, 4000);
    const auto excluded =
        std::find_if(network.segmented_lines_infos.begin(), network.segmented_lines_infos.end(),
                     [&](const auto &segment) { return segment.id == topology.exclusions.front().item_id; });
    ASSERT_NE(excluded, network.segmented_lines_infos.end());
    EXPECT_DOUBLE_EQ(excluded->raw_line.length(), 50);
    EXPECT_DOUBLE_EQ(network.root->vertices.front().x, 4050); // Source order is not reversed.
    EXPECT_DOUBLE_EQ(network.lines.front().vertices.front().x, 4050);
}

TEST(TerminalDanglingDuctTest, MultiLevelRootPickUsesTheSameFeedingSideRule) {
    auto network = two_level_network();
    network.flow_source = NetworkFlowSource::AirTerminals;
    network.lines[0] = path("A", {{4050, 0}, {0, 0}});
    network.root = network.lines[0];
    network.root_pick_point = geometry::Point{500, 0};
    network.segmented_lines_infos[0].raw_line.end = {1000, 0};
    network.lines.push_back(path("C", {{1000, 0}, {1000, 2000}}));
    network.segmented_lines_infos.push_back(
        {"DUCT-004", {{1000, 0}, {4000, 0}}, network.segmented_lines_infos[0].metadata, {{"A", 0}}});
    network.segmented_lines_infos.push_back(
        {"DUCT-006", {{1000, 0}, {1000, 2000}}, network.segmented_lines_infos[0].metadata, {{"C", 0}}});
    network.multi_level->risers[0].connections[0].indicator_outline = {
        {{900, 2000}, {1100, 2000}, {1100, 2200}, {900, 2200}}};
    network.segmented_lines_infos.push_back({"DUCT-005", {{4000, 0}, {4050, 0}}, {}, {{"A", 0}}});
    auto terminal = network.air_terminal_blocks_infos.front();
    terminal.id = "AT-002";
    terminal.raw_block = block("TOP", L"Terminal", {4000, 0});
    terminal.metadata["flow"] = "100";
    network.air_terminal_blocks_infos.push_back(terminal);
    auto &ids = network.multi_level->levels[0].item_ids;
    ids.insert(ids.end(), {"DUCT-004", "DUCT-005", "DUCT-006", "AT-002"});
    const auto topology = TopologyAnalyzer{}.analyze(network);
    ASSERT_EQ(topology.exclusions.size(), 1);
    EXPECT_EQ(topology.exclusions.front().item_id, "DUCT-005");
    EXPECT_EQ(topology.ducts.front().id, "DUCT-001");
    EXPECT_DOUBLE_EQ(topology.ducts.front().line.start.x, 0);
    EXPECT_EQ(topology.ducts.size(), 5);
    const auto flows = resolve_network_flows(network);
    EXPECT_TRUE(flows.complete());
    EXPECT_EQ(flows.root, 600);
}

} // namespace
} // namespace dsd::application::test
