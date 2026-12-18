#include "application/multi_level_model_inputs.hpp"
#include "application/multi_level_topology.hpp"
#include "application/network_input_resolver.hpp"
#include "application/network_properties.hpp"
#include "application/riser_flow_summary.hpp"
#include "multi_level_test_helpers.hpp"

namespace dsd::application::test {
TEST(MultiLevelTopologyTest, OrdersHorizontalAndVerticalDuctsFromFanToTerminal) {
    const auto t = TopologyAnalyzer{}.analyze(two_level_network());
    ASSERT_EQ(t.ducts.size(), 3);
    EXPECT_EQ(t.ducts[0].id, "DUCT-001");
    EXPECT_EQ(t.ducts[1].id, "DUCT-003");
    EXPECT_EQ(t.ducts[2].id, "DUCT-002");
    EXPECT_TRUE(std::holds_alternative<VerticalDuctAxis>(t.ducts[1].axis));
    EXPECT_EQ(t.ducts[1].parent, 0);
    EXPECT_EQ(t.ducts[2].parent, 1);
    ASSERT_EQ(t.air_terminals.size(), 1);
    EXPECT_EQ(t.air_terminals[0].upstream_duct, 2);
    EXPECT_TRUE(t.air_terminals[0].at_duct_end);
}

TEST(MultiLevelTopologyTest, RejectsUpwardFeedsAndUnassignedDucts) {
    auto n = two_level_network();
    n.root = n.lines.back();
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n), std::invalid_argument);
    n = two_level_network();
    n.multi_level->levels[0].item_ids.clear();
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n), std::invalid_argument);
}

TEST(MultiLevelFlowsTest, SumsTerminalsAcrossFloorsAndCopiesSpanInputsWhenChangingMode) {
    auto n = two_level_network();
    n.flow_source = NetworkFlowSource::AirTerminals;
    const auto flows = resolve_network_flows(n);
    ASSERT_TRUE(flows.complete());
    EXPECT_EQ(flows.root, 500);
    EXPECT_EQ(flows.ducts.at("DUCT-003"), 500);
    EXPECT_EQ(read_network_item_metadata(n, NetworkItemType::Segment, "DUCT-003").at("flow"), "500");
    EXPECT_THROW(update_network_item_metadata(n, NetworkItemType::Segment, "DUCT-003", {{"flow", "700"}}),
                 std::invalid_argument);
    set_network_flow_source(n, NetworkFlowSource::ManualDuctFlows, true);
    EXPECT_EQ(n.multi_level->risers[0].spans[0].inputs.at("flow"), "500");
    update_network_item_metadata(n, NetworkItemType::Segment, "DUCT-003", {{"flow", "700"}});
    EXPECT_EQ(resolve_network_flows(n).ducts.at("DUCT-003"), 700);
}

TEST(MultiLevelAnalysisTest, ValidatesLocalElevationsAndTerminalDataAcrossLevels) {
    auto n = two_level_network();
    n.flow_source = NetworkFlowSource::AirTerminals;
    EXPECT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    n.air_terminal_blocks_infos[0].metadata["flow"] = "0";
    EXPECT_FALSE(NetworkAnalyzer{}.analyze(n).ok());
    n = two_level_network();
    n.segmented_lines_infos[1].metadata["elevation"] = "0";
    EXPECT_FALSE(NetworkAnalyzer{}.analyze(n).ok());
    n = two_level_network();
    n.multi_level->risers[0].connections.pop_back();
    EXPECT_FALSE(NetworkAnalyzer{}.analyze(n).ok());
}

TEST(MultiLevelModelInputsTest, ResolvesAbsoluteCODAndAlignsRisersWithoutChangingDrawingSources) {
    const auto n = two_level_network();
    const auto resolved = resolve_multi_level_model_inputs(n);
    EXPECT_DOUBLE_EQ(*resolved.topology.ducts[0].cod_elevation, 7000);
    EXPECT_DOUBLE_EQ(*resolved.topology.ducts[2].cod_elevation, 3000);
    EXPECT_DOUBLE_EQ(resolved.levels.at("LVL-0").translation.x, -8000);
    EXPECT_DOUBLE_EQ(resolved.topology.ducts[0].line.end.x, 2100);
    EXPECT_DOUBLE_EQ(n.segmented_lines_infos[0].raw_line.end.x, 2000);
}

TEST(MultiLevelFlowsTest, ConnectionSummariesIncludeLocalDemandAndAllDownstreamLevels) {
    const auto flows = riser_connection_flows(three_level_network());
    EXPECT_EQ(flows.at("C-001"), 800);
    EXPECT_EQ(flows.at("C-003"), 800);
    EXPECT_EQ(flows.at("C-002"), 500);
    const auto fan = riser_connection_flows(network_with_fan_floor_terminal());
    EXPECT_EQ(fan.at("C-001"), 800);
    EXPECT_EQ(fan.at("C-002"), 500);
}

TEST(MultiLevelTopologyTest, RejectsIncompleteRootsUnknownSpanReferencesAndUnassignedEquipment) {
    auto n = two_level_network();
    n.root->vertices.clear();
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n), std::invalid_argument);
    n = two_level_network();
    n.multi_level->risers[0].spans[0].upper_connection_id = "missing";
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n), std::invalid_argument);
    n = two_level_network();
    std::erase(n.multi_level->levels[1].item_ids, "AT-001");
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n), std::invalid_argument);
    n = two_level_network();
    n.air_terminal_blocks_infos.push_back(n.air_terminal_blocks_infos[0]);
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n), std::invalid_argument);
}
} // namespace dsd::application::test
