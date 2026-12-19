#include "network_test_helpers.hpp"
#include "application/multi_level_drawing.hpp"
#include <limits>
#include <set>

namespace dsd::application::test {
namespace {
TEST(NetworkProcessingTest, AssignsSingleLevelFromBoundaryAndClearsItOutsideLevels) {
    auto n = draft({path("A", {{0, 0}, {4000, 0}})});
    const LevelBoundary floor{{"LVL-002", L"First floor", 4000, "F1"},
                              {{{-100, -100}, {5000, -100}, {5000, 100}, {-100, 100}}}};
    DsdApplication app;
    auto prepared = app.prepare_network(n, {}, {floor});
    ASSERT_TRUE(prepared.single_level);
    EXPECT_EQ(*prepared.single_level, floor.level);
    auto distant = floor;
    for (auto& corner : distant.corners)
        corner.x += 10000;
    EXPECT_FALSE(app.prepare_network(prepared, {}, {distant}).single_level);
    EXPECT_FALSE(app.prepare_network(prepared, {}).single_level);
    EXPECT_THROW((void)app.prepare_network(n, {}, {floor, floor}), std::invalid_argument);
    auto partial = floor;
    partial.corners[1].x = partial.corners[2].x = 2000;
    EXPECT_THROW((void)app.prepare_network(n, {}, {partial}), std::invalid_argument);
}

TEST(NetworkProcessingTest, ProjectsAllSourceAndOutputGeometryToXYRegardlessOfZ) {
    const double ignored_z = std::numeric_limits<double>::quiet_NaN();
    auto input = draft(
        {path("A", {{0, 0, 100}, {2000, 0, 800}}), path("B", {{2000, 0, -900}, {3000, 0, 200}})});
    input.root->vertices.front().z = ignored_z;
    input.lines.front().vertices.front().z = ignored_z;
    input.lines.back().vertices.back().z = ignored_z;
    input.air_terminal_block_names = {L"Terminal"};
    auto terminal = block("T", L"Terminal", {1000, 0});
    terminal.insertion.z = ignored_z;
    terminal.bounds.minimum.z = ignored_z;
    terminal.bounds.maximum.z = ignored_z;
    const auto result = DsdApplication{}.prepare_network(input, {terminal});
    ASSERT_EQ(result.lines.size(), 2);
    ASSERT_EQ(result.segmented_lines_infos.size(), 2);
    ASSERT_EQ(result.air_terminal_blocks_infos.size(), 1);
    for (const auto& vertex : result.root->vertices)
        EXPECT_EQ(vertex.z, 0);
    for (const auto& source : result.lines)
        for (const auto& vertex : source.vertices)
            EXPECT_EQ(vertex.z, 0);
    for (const auto& segment : result.segmented_lines_infos) {
        EXPECT_EQ(segment.raw_line.start.z, 0);
        EXPECT_EQ(segment.raw_line.end.z, 0);
    }
    const auto& equipment = result.air_terminal_blocks_infos.front().raw_block;
    EXPECT_EQ(equipment.insertion.z, 0);
    EXPECT_EQ(equipment.bounds.minimum.z, 0);
    EXPECT_EQ(equipment.bounds.maximum.z, 0);
    for (const auto& rectangles :
         {result.segmented_lines_vis_rectangles, result.air_terminals_blocks_vis_rectangles})
        for (const auto& rectangle : rectangles)
            for (const auto& corner : rectangle.corners)
                EXPECT_EQ(corner.z, 0);
}

TEST(NetworkProcessingTest,
     ProducesEquipmentDefaultsSegmentRectanglesAndAnIdTreeWithoutOwningTheDraft) {
    auto input = draft({path("A", {{0, 0}, {4000, 0}})});
    input.air_terminal_block_names = {L"Terminal"};
    input.damper_block_name = L"Damper";
    const auto result = DsdApplication{}.prepare_network(
        input,
        {block("AT", L"Terminal", {1000, 0}), block("VCD", L"Damper", {3000, 0}),
         block("Unmatched", L"Other", {1000, 0}), block("OffLine", L"Terminal", {1000, 1000})});
    EXPECT_TRUE(input.segmented_lines_infos.empty());
    ASSERT_EQ(result.segmented_lines_infos.size(), 3);
    ASSERT_EQ(result.air_terminal_blocks_infos.size(), 1);
    ASSERT_EQ(result.damper_blocks_infos.size(), 1);
    EXPECT_EQ(result.air_terminal_blocks_infos[0].id, "AT-001");
    EXPECT_EQ(result.damper_blocks_infos[0].id, "VCD-001");
    EXPECT_EQ(
        result.air_terminal_blocks_infos[0].metadata,
        (Metadata{{"flow", "0"}, {"width", "none"}, {"height", "none"}, {"face_size", "none"}}));
    EXPECT_EQ(result.damper_blocks_infos[0].metadata, (Metadata{{"damper_type", "none"},
                                                                {"blade_arrangement", "none"},
                                                                {"width", "AC"},
                                                                {"height", "AC"}}));
    EXPECT_EQ(result.network_ids_tree.root_id, "DUCT-001");
    EXPECT_EQ(result.network_ids_tree.parents.size(), 5);
    EXPECT_EQ(result.segmented_lines_vis_rectangles.size(), 3);
    EXPECT_EQ(result.air_terminals_blocks_vis_rectangles.size(), 1);
    EXPECT_EQ(result.damper_blocks_vis_rectangles.size(), 1);
}
TEST(NetworkProcessingTest, AllowsNoEquipmentSelectionsAndDoesNotInventMatchingBlocks) {
    const auto result = DsdApplication{}.prepare_network(draft({path("A", {{0, 0}, {1000, 0}})}),
                                                         {block("B", L"Terminal", {500, 0})});
    EXPECT_EQ(result.segmented_lines_infos.size(), 1);
    EXPECT_TRUE(result.air_terminal_blocks_infos.empty());
    EXPECT_TRUE(result.damper_blocks_infos.empty());
    EXPECT_EQ(result.network_ids_tree.parents.size(), 1);
}
TEST(NetworkProcessingTest, LoopGeometryAppearsOncePerItemInTheRootedTree) {
    const auto result = DsdApplication{}.prepare_network(
        draft({path("A", {{0, 0}, {1000, 0}}), path("B", {{1000, 0}, {1000, 1000}}),
               path("C", {{1000, 1000}, {0, 1000}}), path("D", {{0, 1000}, {0, 0}})}),
        {});
    ASSERT_EQ(result.segmented_lines_infos.size(), 4);
    ASSERT_EQ(result.network_ids_tree.parents.size(), 4);
    for (const auto& [id, parent] : result.network_ids_tree.parents) {
        std::set<std::string> ancestors{id};
        auto current = parent;
        while (current) {
            EXPECT_TRUE(ancestors.insert(*current).second);
            current = result.network_ids_tree.parents.at(*current);
        }
    }
}
TEST(NetworkProcessingTest, EquipmentAtACrossingProducesFourDuctsAndOneConnectedEquipmentItem) {
    auto input = draft({path("A", {{0, 0, 100}, {2000, 0, 100}}),
                        path("B", {{1000, -1000, 900}, {1000, 1000, 900}})});
    input.damper_block_name = L"Damper";
    const auto result =
        DsdApplication{}.prepare_network(input, {block("VCD", L"Damper", {1000, 0})});
    EXPECT_EQ(result.lines.size(), 2);
    EXPECT_EQ(result.segmented_lines_infos.size(), 4);
    EXPECT_EQ(result.segmented_lines_vis_rectangles.size(), 4);
    ASSERT_EQ(result.damper_blocks_infos.size(), 1);
    EXPECT_EQ(result.damper_blocks_vis_rectangles.size(), 1);
    EXPECT_EQ(result.network_ids_tree.parents.size(), 5);
    EXPECT_EQ(result.network_ids_tree.parents.at("VCD-001"), result.network_ids_tree.root_id);
    for (const auto& segment : result.segmented_lines_infos)
        EXPECT_TRUE(result.network_ids_tree.parents.contains(segment.id));
}
TEST(NetworkProcessingTest, DiscoversPolylineInteriorCrossingsAndKeepsALoopFreeIdTree) {
    const auto result = DsdApplication{}.prepare_network(
        draft({path("A", {{0, 0}, {3000, 0}}),
               path("Polyline", {{1000, -1000}, {1000, 1000}, {2000, 1000}, {2000, -1000}})}),
        {});
    ASSERT_EQ(result.lines.size(), 2);
    EXPECT_EQ(result.segmented_lines_infos.size(), 8);
    EXPECT_EQ(result.segmented_lines_vis_rectangles.size(), 8);
    ASSERT_EQ(result.network_ids_tree.parents.size(), 8);
    for (const auto& [id, parent] : result.network_ids_tree.parents) {
        std::set<std::string> ancestors{id};
        auto current = parent;
        while (current) {
            ASSERT_TRUE(ancestors.insert(*current).second);
            current = result.network_ids_tree.parents.at(*current);
        }
    }
}
TEST(NetworkProcessingTest, EquipmentIntersectionUsesInsertionPointAndItsAdjustableTolerance) {
    auto input = draft({path("A", {{0, 0}, {2000, 0}})});
    input.air_terminal_block_names = {L"Terminal"};
    const auto near = block("B", L"Terminal", {1000, 4});
    EXPECT_EQ(DsdApplication{}.prepare_network(input, {near}).air_terminal_blocks_infos.size(), 1);
    input.options.connection_tolerance_mm = 3;
    EXPECT_TRUE(DsdApplication{}.prepare_network(input, {near}).air_terminal_blocks_infos.empty());
}
TEST(NetworkProcessingTest, KeepsEquipmentMetadataAndIdsWhenRediscoveringTheSameSource) {
    auto input = draft({path("A", {{0, 0}, {2000, 0}})});
    input.air_terminal_block_names = {L"Terminal"};
    const auto source = block("B", L"Terminal", {1000, 0});
    auto first = DsdApplication{}.prepare_network(input, {source});
    first.air_terminal_blocks_infos[0].metadata["width"] = "200";
    first.air_terminal_blocks_infos[0].metadata["height"] = "150";
    const auto refreshed = DsdApplication{}.prepare_network(first, {source});
    EXPECT_EQ(refreshed.air_terminal_blocks_infos[0].id, first.air_terminal_blocks_infos[0].id);
    EXPECT_EQ(refreshed.air_terminal_blocks_infos[0].metadata,
              first.air_terminal_blocks_infos[0].metadata);
}

TEST(NetworkProcessingTest, NewRootRebuildsAllItemsUsingTheExistingEquipmentTemplates) {
    const auto first_root = path("A", {{0, 0}, {4000, 0}});
    const auto second_root = path("B", {{0, 3000}, {4000, 3000}});
    const std::vector<geometry::Block> blocks{
        block("AT-A", L"Terminal", {1000, 0}), block("VCD-A", L"Damper", {3000, 0}),
        block("AT-B", L"Terminal", {1000, 3000}), block("VCD-B", L"Damper", {3000, 3000})};
    auto input = draft({first_root, second_root});
    input.air_terminal_block_names = {L"Terminal"};
    input.damper_block_name = L"Damper";
    const DsdApplication application;
    auto selected = application.prepare_network(input, blocks);
    selected.root = second_root;
    selected.lines = {first_root, second_root};

    const auto result = application.prepare_network(selected, blocks);

    EXPECT_EQ(result.id, input.id);
    EXPECT_EQ(result.air_terminal_block_names, input.air_terminal_block_names);
    EXPECT_EQ(result.damper_block_name, input.damper_block_name);
    ASSERT_EQ(result.lines.size(), 1);
    EXPECT_EQ(result.lines.front().source_id, "B");
    ASSERT_EQ(result.air_terminal_blocks_infos.size(), 1);
    ASSERT_EQ(result.damper_blocks_infos.size(), 1);
    EXPECT_EQ(result.air_terminal_blocks_infos.front().raw_block.source_id, "AT-B");
    EXPECT_EQ(result.damper_blocks_infos.front().raw_block.source_id, "VCD-B");
    EXPECT_EQ(result.segmented_lines_infos.size(), 3);
    EXPECT_EQ(result.segmented_lines_vis_rectangles.size(), 3);
    EXPECT_EQ(result.air_terminals_blocks_vis_rectangles.size(), 1);
    EXPECT_EQ(result.damper_blocks_vis_rectangles.size(), 1);
    EXPECT_EQ(result.network_ids_tree.parents.size(), 5);
    for (const auto& rectangles :
         {result.segmented_lines_vis_rectangles, result.air_terminals_blocks_vis_rectangles,
          result.damper_blocks_vis_rectangles})
        for (const auto& rectangle : rectangles)
            for (const auto& corner : rectangle.corners)
                EXPECT_GE(corner.y, 2900); // No rectangles remain at the previous root.
}

TEST(NetworkProcessingTest, NewEquipmentTemplateReplacesItsMatchesAndRebuildsSegmentation) {
    for (const bool replace_terminal : {true, false}) {
        SCOPED_TRACE(replace_terminal ? "terminal" : "damper");
        auto input = draft({path("A", {{0, 0}, {6000, 0}})});
        input.air_terminal_block_names = {L"Terminal A"};
        input.damper_block_name = L"Damper A";
        const std::vector<geometry::Block> blocks{
            block("AT-A", L"Terminal A", {1000, 0}), block("AT-B", L"Terminal B", {2000, 0}),
            block("VCD-A", L"Damper A", {4000, 0}), block("VCD-B", L"Damper B", {5000, 0})};
        const DsdApplication application;
        auto selected = application.prepare_network(input, blocks);
        const auto old_visualization = replace_terminal
                                           ? selected.air_terminals_blocks_vis_rectangles.front().id
                                           : selected.damper_blocks_vis_rectangles.front().id;
        if (replace_terminal)
            selected.air_terminal_block_names = {L"Terminal B"};
        else
            selected.damper_block_name = L"Damper B";

        const auto result = application.prepare_network(selected, blocks);

        EXPECT_EQ(result.root->source_id, input.root->source_id);
        ASSERT_EQ(result.air_terminal_blocks_infos.size(), 1);
        ASSERT_EQ(result.damper_blocks_infos.size(), 1);
        EXPECT_EQ(result.air_terminal_blocks_infos.front().raw_block.source_id,
                  replace_terminal ? "AT-B" : "AT-A");
        EXPECT_EQ(result.damper_blocks_infos.front().raw_block.source_id,
                  replace_terminal ? "VCD-A" : "VCD-B");
        ASSERT_EQ(result.segmented_lines_infos.size(), 3);
        EXPECT_DOUBLE_EQ(result.segmented_lines_infos[0].raw_line.end.x,
                         replace_terminal ? 2000 : 1000);
        EXPECT_DOUBLE_EQ(result.segmented_lines_infos[1].raw_line.end.x,
                         replace_terminal ? 4000 : 5000);
        EXPECT_EQ(result.segmented_lines_vis_rectangles.size(), 3);
        ASSERT_EQ(result.air_terminals_blocks_vis_rectangles.size(), 1);
        ASSERT_EQ(result.damper_blocks_vis_rectangles.size(), 1);
        const auto& replacement = replace_terminal ? result.air_terminals_blocks_vis_rectangles
                                                   : result.damper_blocks_vis_rectangles;
        EXPECT_NE(replacement.front().id, old_visualization);
        EXPECT_EQ(result.network_ids_tree.parents.size(), 5);
    }
}
TEST(NetworkProcessingTest, PickingTerminalTypesIncludesAllConnectedInstancesAndPreservesTheirProperties) {
    auto input=draft({path("A",{{0,0},{6000,0}})});
    input.air_terminal_block_names=std::vector<std::wstring>{L"Diffuser"};
    const std::vector<geometry::Block> blocks{
        block("T1",L"Diffuser",{1000,0}),block("T2",L"Slot",{3000,0}),
        block("T3",L"Diffuser",{5000,0}),block("T4",L"Diffuser",{5000,1000})};
    auto result=DsdApplication{}.prepare_network(input,blocks);
    ASSERT_EQ(result.air_terminal_blocks_infos.size(),2);
    EXPECT_EQ(result.air_terminal_blocks_infos[0].raw_block.source_id,"T1");
    EXPECT_EQ(result.air_terminal_blocks_infos[1].raw_block.source_id,"T3");
    result.air_terminal_blocks_infos[0].metadata["flow"]="120";
    result.air_terminal_blocks_infos[1].metadata["flow"]="250";
    const auto first=result.air_terminal_blocks_infos[0],second=result.air_terminal_blocks_infos[1];
    result.air_terminal_block_names.push_back(L"Slot");
    result.air_terminal_block_names.push_back(L"Diffuser");
    result=DsdApplication{}.prepare_network(result,blocks);
    ASSERT_EQ(result.air_terminal_blocks_infos.size(),3);
    EXPECT_EQ(result.air_terminal_block_names.size(),2);
    EXPECT_EQ(result.air_terminal_blocks_infos[0].id,first.id);
    EXPECT_EQ(result.air_terminal_blocks_infos[0].metadata,first.metadata);
    EXPECT_EQ(result.air_terminal_blocks_infos[2].id,second.id);
    EXPECT_EQ(result.air_terminal_blocks_infos[2].metadata,second.metadata);
    result.air_terminal_block_names=std::vector<std::wstring>{L"Slot"};
    result=DsdApplication{}.prepare_network(result,blocks);
    ASSERT_EQ(result.air_terminal_blocks_infos.size(),1);
    EXPECT_EQ(result.air_terminal_blocks_infos[0].raw_block.source_id,"T2");
    result.air_terminal_block_names=std::vector<std::wstring>{};
    EXPECT_TRUE(DsdApplication{}.prepare_network(result,blocks).air_terminal_blocks_infos.empty());
}
TEST(NetworkProcessingTest, RejectsEmptyTerminalTypeNamesAndDamperTypeOverlap) {
    auto input = draft({path("A", {{0, 0}, {2000, 0}})});
    input.damper_block_name = L"Damper";
    for (const auto& names : std::vector<std::vector<std::wstring>>{
             {L"Diffuser", L""}, {L"Diffuser", L"Damper"}}) {
        input.air_terminal_block_names = names;
        EXPECT_THROW((void)DsdApplication{}.prepare_network(input,
            {block("D", L"Damper", {1000, 0})}), std::invalid_argument);
    }
}
TEST(NetworkProcessingTest, ShortSegmentsInALoopRemainVisibleForBranchExclusionAndAnalysis) {
    DsdApplication application;
    auto network=application.prepare_network(draft({
        path("ROOT",{{0,0},{2000,0}}),path("SHORT-A",{{2000,0},{2300,0}}),
        path("CLOSING",{{2300,0},{2300,1000}}),path("SHORT-B",{{2300,1000},{2000,1000}}),
        path("RETURN",{{2000,1000},{2000,0}})}),{});
    ASSERT_EQ(network.segmented_lines_infos.size(),5);
    ASSERT_EQ(network.segmented_lines_vis_rectangles.size(),5);
    EXPECT_TRUE(network.excluded_spans.empty());
    for(auto& segment:network.segmented_lines_infos)
        segment.metadata={{"flow","0"},{"width","400"},{"height","200"},{"elevation","3000"},{"elevation_reference","COD"}};
    const auto closing=std::find_if(network.segmented_lines_infos.begin(),network.segmented_lines_infos.end(),[](const auto& segment) {
        return segment.sources.front().source_id=="CLOSING";
    });
    ASSERT_NE(closing,network.segmented_lines_infos.end());
    network=application.exclude_network_branch(network,closing->id);
    const auto analysis=application.analyze_network(network);
    EXPECT_FALSE(analysis.ok());
    EXPECT_TRUE(std::any_of(analysis.issues.begin(),analysis.issues.end(),[](const auto& issue) {
        return issue.message.find("shorter than 400")!=std::string::npos;
    }));
    EXPECT_EQ(network.segmented_lines_vis_rectangles.size(),network.segmented_lines_infos.size());
}
} // namespace
} // namespace dsd::application::test
