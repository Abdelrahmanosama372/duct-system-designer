#include "application/network_3d_generator.hpp"
#include "application/network_model_builder.hpp"
#include "application/network_persistence.hpp"
#include "network_test_helpers.hpp"
#include <set>

namespace dsd::application::test {
namespace {
class NetworkBranchExclusionTest : public ::testing::Test {
protected:
    DsdApplication app;
    std::vector<SourcePath> paths{path("root", {{0, 0}, {2000, 0}}), path("branch", {{2000, 0}, {2000, 2000}}),
                                  path("tail", {{2000, 2000}, {4000, 2000}}), path("main", {{2000, 0}, {4000, 0}})};
    std::vector<geometry::Block> blocks{
        block("end", L"Terminal", {4000, 2000}), block("inline", L"Terminal", {2000, 1000}),
        block("main-end", L"Terminal", {4000, 0}), block("damper", L"Damper", {2000, 2000})};

    DuctNetwork network() {
        auto value = draft(paths);
        value.name = L"Branch exclusion network";
        value.air_terminal_block_names = {L"Terminal"};
        value.damper_block_name = L"Damper";
        value = app.prepare_network(value, blocks);
        for (auto &duct : value.segmented_lines_infos)
            duct.metadata = {{"width", "400"},
                             {"height", "200"},
                             {"flow", "0"},
                             {"elevation", "5000"},
                             {"elevation_reference", "COD"}};
        for (auto &terminal : value.air_terminal_blocks_infos)
            terminal.metadata = {{"flow", "0"}, {"width", "200"}, {"height", "150"}, {"elevation", "1000"}};
        return value;
    }

    std::string branch_id(const DuctNetwork &value) {
        for (const auto &segment : value.segmented_lines_infos)
            if (segment.raw_line.start.x == 2000 && segment.raw_line.end.x == 2000 &&
                std::min(segment.raw_line.start.y, segment.raw_line.end.y) == 0)
                return segment.id;
        throw std::logic_error("Branch fixture has no inlet");
    }
};

TEST_F(NetworkBranchExclusionTest, DescribesAndExcludesOnlyTheSelectedDownstreamBranch) {
    const auto original = network();
    const auto selected = branch_id(original);
    const auto summary = app.describe_network_branch(original, selected);
    EXPECT_EQ(summary.duct_ids.size(), 3);
    EXPECT_EQ(summary.air_terminal_ids.size(), 2);
    EXPECT_EQ(summary.damper_ids.size(), 1);
    const auto updated = app.exclude_network_branch(original, selected);
    ASSERT_EQ(updated.segmented_lines_infos.size(), 1);
    ASSERT_EQ(updated.air_terminal_blocks_infos.size(), 1);
    EXPECT_EQ(updated.air_terminal_blocks_infos.front().raw_block.source_id, "main-end");
    EXPECT_TRUE(updated.damper_blocks_infos.empty());
    EXPECT_FALSE(updated.excluded_spans.empty());
    EXPECT_EQ(updated.segmented_lines_vis_rectangles.size(), 1);
    EXPECT_EQ(updated.air_terminals_blocks_vis_rectangles.size(), 1);
    EXPECT_TRUE(updated.damper_blocks_vis_rectangles.empty());
    EXPECT_EQ(updated.lines.size(), 2);
    std::set<std::string> retained_sources;
    for (const auto &source : updated.segmented_lines_infos.front().sources)
        retained_sources.insert(source.source_id);
    EXPECT_EQ(retained_sources, (std::set<std::string>{"root", "main"}));
    EXPECT_EQ(original.lines.size(), 4);
    EXPECT_EQ(original.segmented_lines_infos.size(), 5);
    for (const auto &duct : updated.segmented_lines_infos)
        EXPECT_EQ(duct.metadata.at("width"), "400");
    EXPECT_EQ(updated.network_ids_tree.parents.size(), 2);
}

TEST_F(NetworkBranchExclusionTest, CanExcludeALoopClosingConnectionBeforeStrictNetworkAnalysis) {
    paths.push_back(path("overlap", {{4000, 0}, {4000, 2000}}));
    const auto original = network();
    EXPECT_THROW((void)TopologyAnalyzer{}.analyze(original), std::invalid_argument);
    const auto tail = std::find_if(original.segmented_lines_infos.begin(), original.segmented_lines_infos.end(),
                                   [](const auto &line) { return line.sources.front().source_id == "tail"; });
    ASSERT_NE(tail, original.segmented_lines_infos.end());
    const auto result = app.exclude_network_branch(original, tail->id);
    EXPECT_NO_THROW((void)TopologyAnalyzer{}.analyze(result));
}

TEST_F(NetworkBranchExclusionTest, RootAndStaleSelectionsCannotBeExcluded) {
    const auto value = network();
    const auto topology = TopologyAnalyzer{}.analyze(value);
    EXPECT_THROW((void)app.exclude_network_branch(value, topology.ducts.front().id), std::invalid_argument);
    EXPECT_THROW((void)app.describe_network_branch(value, "DUCT-999"), std::invalid_argument);
    const auto updated = app.exclude_network_branch(value, branch_id(value));
    EXPECT_THROW((void)app.exclude_network_branch(updated, branch_id(value)), std::invalid_argument);
}

TEST_F(NetworkBranchExclusionTest, NewBlockSplitsDoNotRestoreExcludedDuctsOrFailOnShortIgnoredPieces) {
    const auto original = network();
    auto updated = app.exclude_network_branch(original, branch_id(original));
    const auto retained = updated.segmented_lines_infos;
    // Picking equipment again rediscovers the full source drawing.
    updated.lines = paths;
    blocks.push_back(block("new-small-piece", L"Terminal", {2000, 50}));
    blocks.push_back(block("new-tail-split", L"Damper", {3000, 2000}));
    updated = app.prepare_network(updated, blocks);
    ASSERT_EQ(updated.segmented_lines_infos.size(), retained.size());
    for (std::size_t i = 0; i < retained.size(); ++i) {
        EXPECT_EQ(updated.segmented_lines_infos[i].id, retained[i].id);
        EXPECT_EQ(updated.segmented_lines_infos[i].metadata, retained[i].metadata);
    }
    EXPECT_EQ(updated.air_terminal_blocks_infos.size(), 1);
    EXPECT_TRUE(updated.damper_blocks_infos.empty());
    updated.lines = paths;
    updated.air_terminal_block_names.clear();
    updated.damper_block_name.reset();
    updated = app.prepare_network(updated, {});
    EXPECT_EQ(updated.segmented_lines_infos.size(), 1);
    EXPECT_TRUE(updated.air_terminal_blocks_infos.empty());
}

TEST_F(NetworkBranchExclusionTest, KeepsEquipmentAtTheRetainedUpstreamJunction) {
    blocks.push_back(block("junction-terminal", L"Terminal", {2000, 0}));
    const auto original = network();
    const auto updated = app.exclude_network_branch(original, branch_id(original));
    EXPECT_EQ(updated.air_terminal_blocks_infos.size(), 2);
    EXPECT_EQ(updated.segmented_lines_infos.size(), 2);
    EXPECT_TRUE(std::any_of(updated.air_terminal_blocks_infos.begin(), updated.air_terminal_blocks_infos.end(),
                            [](const auto &terminal) { return terminal.raw_block.source_id == "junction-terminal"; }));
}

TEST_F(NetworkBranchExclusionTest, ExcludesPartOfOnePolylineWithoutRemovingTheRetainedSource) {
    const std::vector<SourcePath> polyline{path("P", {{0, 0}, {2000, 0}, {2000, 2000}, {4000, 2000}})};
    auto value = app.prepare_network(draft(polyline), {});
    const auto topology = TopologyAnalyzer{}.analyze(value);
    ASSERT_EQ(topology.ducts.size(), 3);
    value = app.exclude_network_branch(value, topology.ducts[1].id);
    ASSERT_EQ(value.lines.size(), 1);
    EXPECT_EQ(value.lines.front().source_id, "P");
    value.lines = polyline;
    value = app.prepare_network(value, {});
    ASSERT_EQ(value.segmented_lines_infos.size(), 1);
    EXPECT_DOUBLE_EQ(value.segmented_lines_infos.front().raw_line.length(), 2000);
}

TEST_F(NetworkBranchExclusionTest, PreservesExclusionOfPolylineSpansWithSmallAngleChanges) {
    const std::vector<SourcePath> polyline{path("P", {{0, 0}, {2000, 0}, {2000, 2000}, {4000, 2070}, {6000, 2070}})};
    auto value = app.prepare_network(draft(polyline), {});
    const auto topology = TopologyAnalyzer{}.analyze(value);
    ASSERT_EQ(topology.ducts.size(), 3);
    value = app.exclude_network_branch(value, topology.ducts.back().id);
    EXPECT_EQ(value.excluded_spans.size(), 2);
    value.lines = polyline;
    value.air_terminal_block_names = {L"Terminal"};
    value = app.prepare_network(value, {block("new", L"Terminal", {4000, 2070})});
    EXPECT_EQ(value.segmented_lines_infos.size(), 2);
    EXPECT_TRUE(value.air_terminal_blocks_infos.empty());
}

TEST_F(NetworkBranchExclusionTest, EditingChangesACopyUntilTheNetworkIsRegisteredAgain) {
    auto value = network();
    for (auto &terminal : value.air_terminal_blocks_infos)
        terminal.metadata["flow"] = "250";
    app.register_network(value);
    auto edited = app.exclude_network_branch(app.registered_network(value.id), branch_id(value));
    EXPECT_EQ(app.registered_network(value.id).segmented_lines_infos.size(), 5);
    ASSERT_TRUE(app.analyze_network(edited).ok());
    app.register_network(edited);
    EXPECT_EQ(app.registered_network(value.id).segmented_lines_infos.size(), 1);
    EXPECT_FALSE(app.registered_network(value.id).excluded_spans.empty());
}

TEST_F(NetworkBranchExclusionTest, PersistentExclusionsSurviveReopeningAndRebuilding) {
    auto value = app.exclude_network_branch(network(), branch_id(network()));
    persistence::NetworkRecord record;
    record.registered.network = value;
    const auto saved = persistence::NetworkRecordCodec::encode_network(record);
    auto recovered = persistence::NetworkRecordCodec::decode_network(saved).registered.network;
    ASSERT_EQ(recovered.excluded_spans.size(), value.excluded_spans.size());
    for (std::size_t i = 0; i < value.excluded_spans.size(); ++i) {
        EXPECT_DOUBLE_EQ(recovered.excluded_spans[i].raw_line.length(), value.excluded_spans[i].raw_line.length());
        EXPECT_EQ(recovered.excluded_spans[i].source.source_id, value.excluded_spans[i].source.source_id);
    }
    recovered.root = paths.front();
    recovered.lines = paths;
    recovered = app.prepare_network(recovered, blocks);
    EXPECT_EQ(recovered.segmented_lines_infos.size(), 1);
    const auto plan = persistence::NetworkRecoveryService{}.plan(
        record,
        [](const auto &handle, bool) {
            return handle != "branch" && handle != "tail" && handle != "end" && handle != "inline" &&
                   handle != "damper";
        },
        [](const auto &) { return true; });
    EXPECT_TRUE(plan.consistent());
}

TEST_F(NetworkBranchExclusionTest, RemovingBothCrossBranchesProducesOneContinuousDuct) {
    const auto sources =
        std::vector<SourcePath>{path("main", {{0, -3000}, {0, 3000}}), path("cross", {{-3000, 0}, {3000, 0}})};
    auto value = app.prepare_network(draft(sources), {});
    const auto root_id = value.network_ids_tree.root_id;
    for (auto &segment : value.segmented_lines_infos)
        segment.metadata = {{"width", "400"},
                            {"height", "200"},
                            {"flow", "500"},
                            {"elevation", "3000"},
                            {"elevation_reference", "COD"}};
    for (bool left : {true, false}) {
        const auto found = std::find_if(value.segmented_lines_infos.begin(), value.segmented_lines_infos.end(),
                                        [&](const auto &segment) {
                                            const double x = (segment.raw_line.start.x + segment.raw_line.end.x) / 2;
                                            return left ? x < -1 : x > 1;
                                        });
        ASSERT_NE(found, value.segmented_lines_infos.end());
        value = app.exclude_network_branch(value, found->id);
        if (left)
            EXPECT_EQ(value.segmented_lines_infos.size(), 3);
    }
    ASSERT_EQ(value.segmented_lines_infos.size(), 1);
    EXPECT_EQ(value.segmented_lines_infos.front().id, root_id);
    EXPECT_EQ(value.segmented_lines_infos.front().metadata.at("flow"), "500");
    EXPECT_DOUBLE_EQ(value.segmented_lines_infos.front().raw_line.length(), 6000);
    ASSERT_EQ(value.segmented_lines_vis_rectangles.size(), 1);
    double low = 1e20, high = -1e20;
    for (const auto &point : value.segmented_lines_vis_rectangles.front().corners) {
        low = std::min(low, point.y);
        high = std::max(high, point.y);
    }
    EXPECT_DOUBLE_EQ(low, -2750);
    EXPECT_DOUBLE_EQ(high, 2750);
    auto model = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(value, {150, 300, 1.0}));
    EXPECT_EQ(model->topology.ducts.size(), 1);
    EXPECT_EQ(model->plan_geometry.size(), 1);
    RegisteredNetwork record{value, std::nullopt};
    record.model = model;
    EXPECT_EQ(Network3DGenerator{}.generate(record, {true, false, false}).size(), 1);
    const auto metadata = value.segmented_lines_infos.front().metadata;
    value.lines = sources;
    value = app.prepare_network(value, {});
    ASSERT_EQ(value.segmented_lines_infos.size(), 1);
    EXPECT_EQ(value.segmented_lines_infos.front().id, root_id);
    EXPECT_EQ(value.segmented_lines_infos.front().metadata, metadata);
    EXPECT_DOUBLE_EQ(value.segmented_lines_infos.front().raw_line.length(), 6000);
}

TEST_F(NetworkBranchExclusionTest, KeepsInputTransitionsAcrossExclusionAndRefresh) {
    for (const auto &key : {"width", "height", "elevation", "elevation_reference", "flow"}) {
        auto value = network();
        const auto main = std::find_if(value.segmented_lines_infos.begin(), value.segmented_lines_infos.end(),
                                       [](const auto &segment) { return segment.sources.front().source_id == "main"; });
        ASSERT_NE(main, value.segmented_lines_infos.end());
        main->metadata[key] = std::string(key) == "elevation_reference" ? "BOD" : "600";
        const auto expected = main->metadata;
        const auto id = main->id;
        value = app.exclude_network_branch(value, branch_id(value));
        ASSERT_EQ(value.segmented_lines_infos.size(), 2) << key;
        value.lines = paths;
        value = app.prepare_network(value, blocks);
        ASSERT_EQ(value.segmented_lines_infos.size(), 2) << key;
        const auto retained = std::find_if(value.segmented_lines_infos.begin(), value.segmented_lines_infos.end(),
                                           [&](const auto &segment) { return segment.id == id; });
        ASSERT_NE(retained, value.segmented_lines_infos.end());
        EXPECT_EQ(retained->metadata, expected);
    }
}
} // namespace
} // namespace dsd::application::test
