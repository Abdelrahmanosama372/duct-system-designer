#include "application/network_persistence.hpp"
#include "geometry/plan_paths.hpp"
#include "multi_level_test_helpers.hpp"

namespace dsd::application::test {
namespace {
using namespace persistence;

class MultiLevelPersistenceTest : public ::testing::Test {
protected:
    DsdApplication app;
    ProjectInformation project;

    MultiLevelPersistenceTest() {
        project.building_levels = {
            {"LVL-0", L"Ground", 0, "A0"}, {"LVL-1", L"First", 4000, "A1"}, {"LVL-2", L"Middle", 2000, "A2"}};
        app.register_project_information(project);
    }

    NetworkRecord sample(DuctNetwork network = three_level_network()) {
        network.document_key = "runtime:AA";
        network.multi_level->levels[0].air_terminal_block_names = {L"A", L"B"};
        network.multi_level->levels[1].damper_block_name = L"Damper";
        app.register_network(network);
        NetworkRecord record;
        record.registered = app.registered_network_record(network.id);
        record.space_handle = "AA";
        return record;
    }

    NetworkRecord roundtrip(const NetworkRecord &record) {
        return NetworkRecordCodec::decode_network(NetworkRecordCodec::encode_network(record));
    }
};

TEST_F(MultiLevelPersistenceTest, RetainsLevelMembershipStableIdsAndSizingInputs) {
    auto record = sample();
    const auto saved = roundtrip(record);
    const auto &original = *record.registered.network.multi_level;
    const auto &restored = *saved.registered.network.multi_level;
    ASSERT_EQ(restored.levels.size(), 3);
    EXPECT_EQ(restored.levels[0].item_ids, original.levels[0].item_ids);
    EXPECT_EQ(restored.levels[0].air_terminal_block_names, (std::vector<std::wstring>{L"A", L"B"}));
    EXPECT_EQ(restored.levels[1].damper_block_name, L"Damper");
    EXPECT_EQ(restored.levels[0].boundary_handle, "A1");
    EXPECT_DOUBLE_EQ(restored.levels[0].floor_elevation_mm, 4000);
    ASSERT_EQ(restored.risers.size(), 1);
    EXPECT_EQ(restored.risers[0].id, "R-01");
    EXPECT_EQ(restored.risers[0].spans[1].id, "DUCT-005");
    EXPECT_EQ(restored.risers[0].spans[1].inputs, original.risers[0].spans[1].inputs);
    EXPECT_EQ(saved.registered.network.segmented_lines_infos[0].sources[0].source_id, "A");
    EXPECT_EQ(saved.registered.network.segmented_lines_infos[0].raw_line.end.x, 2000);
    EXPECT_EQ(saved.registered.network.sizing.increment_mm, record.registered.network.sizing.increment_mm);
}

TEST_F(MultiLevelPersistenceTest, OriginalSourcesContainHandlesOnlyAndNoRuntimeDocumentKey) {
    const auto saved = roundtrip(sample());
    EXPECT_TRUE(saved.registered.network.document_key.empty());
    ASSERT_TRUE(saved.registered.network.root);
    EXPECT_EQ(saved.registered.network.root->source_id, "A");
    EXPECT_TRUE(saved.registered.network.root->vertices.empty());
    EXPECT_TRUE(saved.registered.network.lines[0].vertices.empty());
    const auto &connection = saved.registered.network.multi_level->risers[0].connections[0];
    EXPECT_EQ(connection.source_handle, "B1");
    for (const auto &point : connection.indicator_outline) {
        EXPECT_EQ(point.x, 0);
        EXPECT_EQ(point.y, 0);
    }
    EXPECT_EQ(saved.registered.network.air_terminal_blocks_infos[0].raw_block.source_id, "F");
    EXPECT_EQ(saved.registered.network.air_terminal_blocks_infos[0].raw_block.insertion.x, 0);
}

TEST_F(MultiLevelPersistenceTest, RestoresDerivedTopologyAndReadyModelWithoutReanalysis) {
    const auto original = sample();
    auto saved = roundtrip(original);
    const auto &source = *original.registered.model;
    const auto &model = *saved.registered.model;
    ASSERT_EQ(model.topology.ducts.size(), source.topology.ducts.size());
    for (std::size_t i = 0; i < model.topology.ducts.size(); ++i) {
        const auto &duct = model.topology.ducts[i];
        EXPECT_EQ(duct.axis.index(), source.topology.ducts[i].axis.index());
        if (const auto *vertical = std::get_if<VerticalDuctAxis>(&duct.axis)) {
            const auto &expected = std::get<VerticalDuctAxis>(source.topology.ducts[i].axis);
            EXPECT_EQ(vertical->riser_id, expected.riser_id);
            EXPECT_EQ(vertical->upper_connection_id, expected.upper_connection_id);
            EXPECT_EQ(vertical->lower_floor_mm, expected.lower_floor_mm);
        }
    }
    const auto &terminal = model.topology.air_terminals[1];
    EXPECT_EQ(terminal.block.raw_block.insertion.x, source.topology.air_terminals[1].block.raw_block.insertion.x);
    EXPECT_EQ(terminal.absolute_neck_elevation, source.topology.air_terminals[1].absolute_neck_elevation);
    EXPECT_EQ(model.placements.size(), source.placements.size());
    EXPECT_EQ(model.plan_geometry.size(), source.plan_geometry.size());
    project.building_levels[0].elevation_mm = -1000;
    app.register_project_information(project);
    app.restore_networks({saved.registered});
    EXPECT_FALSE(app.prepare_3d_export({saved.registered.network.id}).solids.empty());
    EXPECT_EQ(app.registered_network(saved.registered.network.id).multi_level->levels[1].floor_elevation_mm, 0);
}

TEST_F(MultiLevelPersistenceTest, MissingSourceBlocksAllOutputRecoveryAndPreservesRegistration) {
    auto saved = roundtrip(sample());
    saved.entities.emplace_back(); // A missing output must not even be checked when a source is absent.
    for (const auto &missing : {"A", "B", "F", "B1", "B0", "B2", "A0", "A1", "A2"}) {
        auto record = saved;
        int output_checks = 0;
        const auto plan = NetworkRecoveryService{}.plan(
            record,
            [&](const auto &handle, bool block) {
                if (handle == "F")
                    EXPECT_TRUE(block);
                if (handle == "B1" || handle == "A0")
                    EXPECT_FALSE(block);
                return handle != missing;
            },
            [&](const auto &) {
                ++output_checks;
                return false;
            },
            project.building_levels);
        EXPECT_FALSE(plan.consistent()) << missing;
        EXPECT_EQ(plan.missing_sources, (std::vector<std::string>{missing}));
        EXPECT_TRUE(plan.missing_entities.empty());
        EXPECT_EQ(output_checks, 0);
        record.registered.missing_source_handles = plan.missing_sources;
        app.restore_networks({record.registered});
        EXPECT_EQ(app.registered_networks().size(), 1);
        EXPECT_THROW((void)app.prepare_3d_export({record.registered.network.id}), std::invalid_argument);
        EXPECT_THROW((void)app.prepare_network_generation(record.registered.network.id, {150, 300, 1}),
                     std::invalid_argument);
    }
}

TEST_F(MultiLevelPersistenceTest, RequiresReferencedProjectLevelButKeepsElevationSnapshot) {
    const auto record = sample();
    const auto source_exists = [](const auto &, bool) { return true; };
    const auto output_exists = [](const auto &) { return true; };
    project.building_levels[0].elevation_mm = -900;
    auto plan = NetworkRecoveryService{}.plan(record, source_exists, output_exists, project.building_levels);
    EXPECT_TRUE(plan.consistent());
    EXPECT_EQ(record.registered.network.multi_level->levels[1].floor_elevation_mm, 0);
    project.building_levels.erase(project.building_levels.begin());
    plan = NetworkRecoveryService{}.plan(record, source_exists, output_exists, project.building_levels);
    EXPECT_EQ(plan.missing_sources, (std::vector<std::string>{"level:LVL-0"}));
}

TEST_F(MultiLevelPersistenceTest, RecoversOnlyMissingOutputDefinitionsAndHonorsIntentionalRemoval) {
    auto record = sample();
    for (const auto group : {OutputGroup::Geometry, OutputGroup::Visualization, OutputGroup::Annotation}) {
        EntityDefinition output;
        output.group = group;
        output.handle = std::to_string(record.entities.size());
        record.entities.push_back(output);
    }
    const auto source_exists = [](const auto &, bool) { return true; };
    const auto output_exists = [](const auto &entity) { return entity.handle != "1"; };
    auto plan = NetworkRecoveryService{}.plan(record, source_exists, output_exists, project.building_levels);
    EXPECT_TRUE(plan.consistent());
    EXPECT_EQ(plan.missing_entities, (std::vector<std::size_t>{1}));
    record.entities.clear();
    plan = NetworkRecoveryService{}.plan(record, source_exists, output_exists, project.building_levels);
    EXPECT_TRUE(plan.missing_entities.empty());
}

TEST_F(MultiLevelPersistenceTest, RestoresGeneratedSymbolsAndSharedModelIdentity) {
    auto record = sample(two_level_network());
    const auto id = record.registered.network.id;
    app.set_geometry_output_settings(id, {true, L"Ducts", L"Axes", 150, 300, 1.5});
    app.commit_network_generation(app.prepare_network_generation(id, {150, 300, 1.5}));
    record.registered = app.registered_network_record(id);
    EntityDefinition symbol;
    symbol.handle = "DD";
    symbol.kind = EntityKind::Polyline;
    symbol.layer.name = L"Ducts";
    symbol.tag_app = L"DSD_GEOMETRY";
    symbol.tag_strings = {std::wstring(id.begin(), id.end())};
    symbol.points = {{2000, -100}, {2200, -100}, {2200, 100}, {2000, 100}};
    symbol.bulges = {0, 0, 0, 0};
    symbol.closed = true;
    symbol.component_id = record.registered.model->topology.ducts[1].component_id;
    record.entities.push_back(symbol);
    const auto saved = roundtrip(record);
    ASSERT_TRUE(saved.registered.generation);
    const auto &generation = *saved.registered.generation;
    EXPECT_EQ(generation.model, saved.registered.model);
    EXPECT_EQ(generation.system, saved.registered.model->system);
    EXPECT_TRUE(saved.registered.geometry_settings->centerlines);
    EXPECT_EQ(saved.registered.geometry_settings->centerline_layer, L"Axes");
    const auto paths = geometry::trace_plan_paths(generation.geometry.at(*symbol.component_id));
    EXPECT_EQ(paths.size(), 6);
    EXPECT_EQ(std::count_if(paths.begin(), paths.end(), [](const auto &p) { return p.closed; }), 2);
    ASSERT_EQ(saved.entities.size(), 1);
    EXPECT_EQ(saved.entities[0].handle, "DD");
    EXPECT_EQ(saved.entities[0].component_id, symbol.component_id);
    EXPECT_TRUE(saved.entities[0].closed);
}

TEST_F(MultiLevelPersistenceTest, RetainsIndependentRisersAndBasementTerminalPlacements) {
    auto network = two_riser_network();
    project.building_levels[0].elevation_mm = -4000;
    network.multi_level->levels[1].floor_elevation_mm = -4000;
    network.air_terminal_blocks_infos[1].raw_block.rotation = 0.7;
    app.register_project_information(project);
    const auto original = sample(network);
    const auto saved = roundtrip(original);
    ASSERT_EQ(saved.registered.network.multi_level->risers.size(), 2);
    EXPECT_EQ(saved.registered.network.multi_level->risers[1].spans[0].id, "DUCT-007");
    const auto &terminal = saved.registered.model->topology.air_terminals[1];
    EXPECT_DOUBLE_EQ(*terminal.absolute_neck_elevation, -3000);
    EXPECT_DOUBLE_EQ(terminal.block.raw_block.rotation, 0.7);
    EXPECT_EQ(terminal.block.raw_block.insertion.x,
              original.registered.model->topology.air_terminals[1].block.raw_block.insertion.x);
    app.restore_networks({saved.registered});
    const auto solids = app.prepare_3d_export({saved.registered.network.id}, {false, false, true});
    EXPECT_EQ(solids.solids.size(), 2);
}

TEST_F(MultiLevelPersistenceTest, RejectsBrokenSavedSpanReferences) {
    auto record = sample();
    record.registered.network.multi_level->risers[0].spans[0].lower_connection_id = "missing";
    EXPECT_THROW((void)roundtrip(record), std::invalid_argument);
}
} // namespace
} // namespace dsd::application::test
