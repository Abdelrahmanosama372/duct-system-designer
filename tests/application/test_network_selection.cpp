#include "application/network_properties.hpp"
#include "application/network_selection.hpp"
#include "application/visualization_rectangle_factory.hpp"
#include "multi_level_test_helpers.hpp"
namespace dsd::application::test {
namespace {
DuctNetwork selection_network() {
    auto network = three_level_network();
    network.flow_source = NetworkFlowSource::ManualDuctFlows;
    auto terminal = network.air_terminal_blocks_infos[1];
    terminal.id = "AT-003";
    terminal.raw_block = block("other", L"Another terminal type", {4000, 0});
    terminal.metadata["flow"] = "125";
    network.air_terminal_blocks_infos.push_back(terminal);
    network.segmented_lines_infos.push_back({"DUCT-006",
                                             {{4000, 1000}, {5000, 1000}},
                                             network.segmented_lines_infos[0].metadata,
                                             {{"extra", 0}}});
    network.multi_level->levels[2].item_ids.insert(network.multi_level->levels[2].item_ids.end(),
                                                   {"AT-003", "DUCT-006"});
    for (const auto &segment : network.segmented_lines_infos)
        network.segmented_lines_vis_rectangles.push_back(
            VisualizationRectangleFactory{}.create_for_segment(network.id, segment,
                                                               network.options));
    for (const auto &terminal : network.air_terminal_blocks_infos)
        network.air_terminals_blocks_vis_rectangles.push_back(
            VisualizationRectangleFactory{}.create_for_block(
                network.id, terminal, NetworkItemType::AirTerminal, network.options));
    return network;
}
const auto &visual_for(const auto &rectangles, const std::string &item) {
    return *std::find_if(rectangles.begin(), rectangles.end(),
                         [&](const auto &r) { return r.item_id == item; });
}
TEST(NetworkSelectionTest, SelectsTerminalTypesOnTheAnchorsLevelAndKeepsItsValuesFirst) {
    const auto network = selection_network();
    const auto &anchor = visual_for(network.air_terminals_blocks_vis_rectangles, "AT-003");
    const auto group = select_visualizations_on_level(network, anchor.id);
    EXPECT_EQ(group.type, NetworkItemType::AirTerminal);
    EXPECT_EQ(group.item_ids, (std::vector<std::string>{"AT-003", "AT-002"}));
    EXPECT_EQ(group.visualization_ids.front(), anchor.id);
    EXPECT_EQ(network.air_terminal_blocks_infos[1].metadata.at("flow"), "300");
    EXPECT_EQ(network.air_terminal_blocks_infos[2].metadata.at("flow"), "125");
}
TEST(NetworkSelectionTest, DuctGroupsExcludeRiserSymbolsAndOtherLevels) {
    auto network = selection_network();
    network.segmented_lines_vis_rectangles.push_back(
        {"riser-visual", "DUCT-003", NetworkItemType::Segment, {}, {}});
    const auto &anchor = visual_for(network.segmented_lines_vis_rectangles, "DUCT-006");
    const auto group = select_visualizations_on_level(network, anchor.id);
    EXPECT_EQ(group.item_ids, (std::vector<std::string>{"DUCT-006", "DUCT-004"}));
    EXPECT_EQ(group.visualization_ids.size(), 2);
    EXPECT_THROW(select_visualizations_on_level(network, "riser-visual"), std::invalid_argument);
    const auto &root = visual_for(network.segmented_lines_vis_rectangles, "DUCT-001");
    EXPECT_EQ(select_visualizations_on_level(network, root.id).item_ids,
              (std::vector<std::string>{"DUCT-001"}));
}
TEST(NetworkSelectionTest, SingleLevelGroupsContainAllItemsOfTheSelectedType) {
    auto network = selection_network();
    network.multi_level.reset();
    const auto &anchor = visual_for(network.air_terminals_blocks_vis_rectangles, "AT-002");
    const auto group = select_visualizations_on_level(network, anchor.id);
    EXPECT_EQ(group.item_ids, (std::vector<std::string>{"AT-002", "AT-001", "AT-003"}));
    EXPECT_EQ(group.visualization_ids.size(), 3);
}
TEST(NetworkSelectionTest, ExistingBulkApplyUpdatesOnlyTheSelectedLevel) {
    auto network = selection_network();
    const auto &anchor = visual_for(network.air_terminals_blocks_vis_rectangles, "AT-003");
    const auto group = select_visualizations_on_level(network, anchor.id);
    update_network_items_metadata(network, group.type, group.item_ids, {{"flow", "750"}});
    EXPECT_EQ(network.air_terminal_blocks_infos[0].metadata.at("flow"), "500");
    EXPECT_EQ(network.air_terminal_blocks_infos[1].metadata.at("flow"), "750");
    EXPECT_EQ(network.air_terminal_blocks_infos[2].metadata.at("flow"), "750");
}
TEST(NetworkSelectionTest, RejectsMissingOrAmbiguousLevelInformationAndUnknownVisuals) {
    auto network = selection_network();
    const auto anchor = visual_for(network.air_terminals_blocks_vis_rectangles, "AT-003").id;
    EXPECT_THROW(select_visualizations_on_level(network, "missing"), std::invalid_argument);
    std::erase(network.multi_level->levels[2].item_ids, "AT-003");
    EXPECT_THROW(select_visualizations_on_level(network, anchor), std::invalid_argument);
    network.multi_level->levels[2].item_ids.push_back("AT-003");
    network.multi_level->levels[0].item_ids.push_back("AT-003");
    EXPECT_THROW(select_visualizations_on_level(network, anchor), std::invalid_argument);
}
} // namespace
} // namespace dsd::application::test
