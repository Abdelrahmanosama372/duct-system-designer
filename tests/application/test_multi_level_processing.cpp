#include "multi_level_test_helpers.hpp"

namespace dsd::application::test {
TEST(MultiLevelProcessingTest, DiscoversEachLevelAndPreservesIdsAndUserMetadataOnRefresh) {
    auto n = two_level_network();
    n.multi_level->levels[1].air_terminal_block_names = {L"Terminal"};
    // Include original indicators and crosses in the same layer as source ducts.
    n.lines.push_back({"B1", L"Ducts", {{2000, -100}, {2200, -100}, {2200, 100}, {2000, 100}}, true});
    n.lines.push_back(path("cross", {{2000, -100}, {2200, 100}}));
    const std::vector<LevelBoundary> boundaries{
        {{"LVL-1", L"First", 4000, "A1"}, {{{-1000, -1000}, {4000, -1000}, {4000, 1000}, {-1000, 1000}}}},
        {{"LVL-0", L"Ground", 0, "A0"}, {{{7000, -1000}, {11000, -1000}, {11000, 1000}, {7000, 1000}}}}};
    const std::vector<geometry::Block> blocks{n.air_terminal_blocks_infos[0].raw_block};
    auto prepared = DsdApplication{}.prepare_network(n, blocks, boundaries);
    ASSERT_EQ(prepared.lines.size(), 2);
    ASSERT_EQ(prepared.segmented_lines_infos.size(), 2);
    ASSERT_EQ(prepared.air_terminal_blocks_infos.size(), 1);
    EXPECT_EQ(prepared.segmented_lines_infos[0].metadata.at("flow"), "500");
    EXPECT_EQ(prepared.multi_level->risers[0].spans[0].id, "DUCT-003");
    const auto refreshed = DsdApplication{}.prepare_network(prepared, blocks, boundaries);
    EXPECT_EQ(refreshed.segmented_lines_infos[0].id, prepared.segmented_lines_infos[0].id);
    EXPECT_EQ(refreshed.air_terminal_blocks_infos[0].id, "AT-001");
    EXPECT_EQ(refreshed.network_ids_tree.parents.at("DUCT-002"), "DUCT-003");
}

TEST(MultiLevelProcessingTest, DoesNotClipConnectedPathsAtTheLevelBoundary) {
    auto n = draft({path("A", {{0, 0}, {1000, 0}}), path("B", {{3000, 0}, {1000, 0}})});
    n.multi_level = MultiLevelDefinition{};
    const std::vector<LevelBoundary> levels{
        {{"LVL-0", L"Ground", 0, "A0"}, {{{-500, -500}, {1500, -500}, {1500, 500}, {-500, 500}}}}};
    const auto prepared = DsdApplication{}.prepare_network(n, {}, levels);
    EXPECT_EQ(prepared.lines.size(), 2);
    ASSERT_EQ(prepared.segmented_lines_infos.size(), 1);
    EXPECT_DOUBLE_EQ(prepared.segmented_lines_infos[0].raw_line.length(), 3000);
}
} // namespace dsd::application::test
