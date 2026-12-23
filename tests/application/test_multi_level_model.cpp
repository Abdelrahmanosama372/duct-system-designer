#include "../../src/application/src/multi_level_assembly.hpp"
#include "application/multi_level_model_builder.hpp"
#include "application/network_input_resolver.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/geometry_3d_constructor.hpp"
#include "geometry/plan_paths.hpp"
#include "multi_level_test_helpers.hpp"

namespace dsd::application::test {
TEST(MultiLevelFloorAssemblyTest, ReusesFloorGeometryAndBuildsActualVerticalDucts) {
    const auto a = detail::assemble_multi_level_floors(two_level_network(), {150, 300, 1});
    ASSERT_EQ(a.ducts.size(), 3);
    const auto &span = dynamic_cast<const ductsystem::RectangularDuct &>(a.ducts[1]->component());
    EXPECT_DOUBLE_EQ(*span.length, 4000);
    EXPECT_NEAR(a.model.placements.at(span.id).longitudinal_axis.z, -1, 1e-9);
    EXPECT_DOUBLE_EQ(a.model.placements.at(span.id).origin.z, 7000);
    EXPECT_DOUBLE_EQ(a.model.topology.air_terminals[0].block.raw_block.insertion.x, 0);
    EXPECT_FALSE(a.model.plan_geometry.contains(span.id));
    EXPECT_FALSE(a.model.plan_geometry.empty());
}

TEST(MultiLevelRiserAssemblyTest, ConnectsFloorsWithElbowsAndTrimsPhysicalSpanLength) {
    auto a = detail::assemble_multi_level_floors(two_level_network(), {150, 300, 1});
    detail::connect_multi_level_risers(a);
    ductsystem::DuctSystem system{"Multi", ductsystem::DuctFittingTree{a.ducts.front()}, *a.config};
    EXPECT_EQ(system.preorder_traversal().size(), 8);
    const auto &span = dynamic_cast<const ductsystem::RectangularDuct &>(a.ducts[1]->component());
    EXPECT_DOUBLE_EQ(*span.length, 3400);
    EXPECT_DOUBLE_EQ(span.elevation->inlet_cod_mm, 6700);
    EXPECT_DOUBLE_EQ(span.elevation->outlet_cod_mm, 3300);
}

TEST(MultiLevelModelTest, GeneratesOneSharedSystemWithSolidsAndCrossedRiserSymbols) {
    const auto model = MultiLevelNetworkModelBuilder{}.build(two_level_network(), {150, 300, 1});
    ASSERT_TRUE(model.system);
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    EXPECT_NO_THROW(visitor.construct());
    EXPECT_EQ(visitor.representations().size(), model.system->preorder_traversal().size());
    const auto span = model.topology.ducts[1].component_id;
    ASSERT_TRUE(model.plan_geometry.contains(span));
    EXPECT_EQ(model.plan_geometry.at(span).primitives.size(), 12);
}

TEST(MultiLevelRegistrationTest, RegistersOneNetworkAndExportsAllSolidsFromItsSharedModel) {
    DsdApplication app;
    ProjectInformation project;
    project.building_levels = {{"LVL-0", L"Ground", 0, "A0"}, {"LVL-1", L"First", 4000, "A1"}};
    app.register_project_information(project);
    auto n = two_level_network();
    EXPECT_NO_THROW(app.register_network(n));
    ASSERT_EQ(app.registered_networks().size(), 1);
    const auto result = app.prepare_3d_export({n.id});
    EXPECT_FALSE(result.solids.empty());
    EXPECT_TRUE(app.prepare_network_generation(n.id, {150, 300, 1}).system);
}

TEST(MultiLevelModelTest, AcceptsAbsoluteTerminalElevationsBelowZeroWithoutUsingDrawingZ) {
    auto n = two_level_network();
    for (auto &level : n.multi_level->levels)
        level.floor_elevation_mm -= 8000;
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    ASSERT_EQ(model.topology.air_terminals.size(), 1);
    EXPECT_EQ(model.topology.air_terminals[0].absolute_neck_elevation, -7000);
    EXPECT_EQ(model.topology.air_terminals[0].block.metadata.at("elevation"), "1000");
}

TEST(MultiLevelModelTest, ContinuingRiserFeedsIntermediateFloorThroughTakeoff) {
    auto n = three_level_network();
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    const auto flows = resolve_network_flows(n);
    EXPECT_EQ(flows.root, 800);
    EXPECT_EQ(flows.ducts.at("DUCT-003"), 800);
    EXPECT_EQ(flows.ducts.at("DUCT-005"), 500);
    int takeoffs = 0;
    for (const auto *node : model.system->preorder_traversal())
        takeoffs += dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&node->component()) != nullptr;
    EXPECT_EQ(takeoffs, 1);
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    EXPECT_NO_THROW(visitor.construct());
}

TEST(MultiLevelModelTest, InsertsVerticalReducerWhenShaftDimensionsChangeBetweenFloors) {
    auto n = three_level_network();
    n.multi_level->risers[0].spans[1].inputs["width"] = "350";
    n.multi_level->risers[0].spans[1].inputs["height"] = "150";
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    int vertical_reducers = 0;
    for (const auto *node : model.system->preorder_traversal())
        if (const auto *reducer = dynamic_cast<const ductsystem::RectangularReducer *>(&node->component()))
            vertical_reducers += std::abs(model.placements.at(reducer->id).longitudinal_axis.z) > 0.99;
    EXPECT_GE(vertical_reducers, 1);
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    EXPECT_NO_THROW(visitor.construct());
}

TEST(MultiLevelModelTest, FanFloorCanServeItsOwnTerminalsAndSeparateRisers) {
    const auto local = network_with_fan_floor_terminal();
    EXPECT_EQ(resolve_network_flows(local).root, 800);
    EXPECT_EQ(resolve_network_flows(local).ducts.at("DUCT-003"), 500);
    EXPECT_NO_THROW(MultiLevelNetworkModelBuilder{}.build(local, {150, 300, 1}));
    const auto n = two_riser_network();
    const auto flows = resolve_network_flows(n);
    EXPECT_EQ(flows.root, 800);
    EXPECT_EQ(flows.ducts.at("DUCT-003"), 500);
    EXPECT_EQ(flows.ducts.at("DUCT-007"), 300);
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    EXPECT_NO_THROW(visitor.construct());
    EXPECT_EQ(model.topology.air_terminals.size(), 2);
}

TEST(MultiLevelModelTest, IgnoresUnusedLevelConfigurationAndKeepsSizedSymbolAxesConsistent) {
    auto n = two_level_network();
    n.multi_level->levels.push_back({"LVL-unused", {}, {L"Terminal"}, {}, 10000});
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    const auto id = model.topology.ducts[1].component_id;
    const auto &edge = std::get<geometry::Line>(model.plan_geometry.at(id).primitives[0]);
    const auto &frame = model.placements.at(id);
    EXPECT_NEAR((edge.end.x - edge.start.x) * frame.width_axis.x + (edge.end.y - edge.start.y) * frame.width_axis.y,
                400, 1e-9);
}

TEST(MultiLevelEditingTest, ExcludesHorizontalBranchesWithoutDiscardingRiserConnections) {
    DsdApplication app;
    const auto n = network_with_fan_floor_terminal();
    const auto updated = app.exclude_network_branch(n, "DUCT-004");
    EXPECT_EQ(updated.air_terminal_blocks_infos.size(), 1);
    EXPECT_EQ(resolve_network_flows(updated).root, 500);
    EXPECT_EQ(updated.multi_level->risers.size(), 1);
    EXPECT_THROW(app.exclude_network_branch(n, "DUCT-005"), std::invalid_argument);
}

TEST(MultiLevelModelTest, MatchesRectangularShaftSectionsAtPerpendicularFloorOutlets) {
    auto n = two_level_network();
    auto &branch = n.segmented_lines_infos[1];
    branch.raw_line = {{10000, 200}, {10000, 2200}};
    n.lines[1].vertices = {branch.raw_line.start, branch.raw_line.end};
    n.air_terminal_blocks_infos[0].raw_block = block("F", L"Terminal", branch.raw_line.end);
    n.multi_level->risers[0].connections[1].indicator_outline = {{{9900, 0}, {10100, 0}, {10100, 200}, {9900, 200}}};
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    bool found = false;
    for (const auto *node : model.system->preorder_traversal())
        if (const auto *elbow = dynamic_cast<const ductsystem::RectangularElbow *>(&node->component());
            elbow && elbow->orientation == ductsystem::ElbowOrientation::Upward) {
            found = true;
            EXPECT_EQ(elbow->width, 200);
            EXPECT_EQ(elbow->height, 400);
        }
    EXPECT_TRUE(found);
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    EXPECT_NO_THROW(visitor.construct());
}

TEST(MultiLevelModelTest, UsesAnOrientedTransitionForAnObliqueRiserOutlet) {
    auto n = two_level_network();
    const geometry::Transform2D rotation{{10000, 0}, 0.4};
    auto &branch = n.segmented_lines_infos[1];
    branch.raw_line = {{10000, 0}, rotation.apply({-2000, 0})};
    n.lines[1].vertices = {branch.raw_line.start, branch.raw_line.end};
    n.air_terminal_blocks_infos[0].raw_block = block("F", L"Terminal", branch.raw_line.end);
    auto &corners = n.multi_level->risers[0].connections[1].indicator_outline;
    for (auto &point : corners)
        point = rotation.apply({point.x - 10000, point.y});
    const auto model = MultiLevelNetworkModelBuilder{}.build(n, {150, 300, 1});
    bool found = false;
    for (const auto *node : model.system->preorder_traversal())
        if (const auto *reducer = dynamic_cast<const ductsystem::RectangularReducer *>(&node->component()))
            found |= std::abs(reducer->outlet_rotation) > 0.1 &&
                     std::abs(model.placements.at(reducer->id).longitudinal_axis.z) > 0.99;
    EXPECT_TRUE(found);
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    EXPECT_NO_THROW(visitor.construct());
}

TEST(MultiLevelPlanOutputTest, ConvertsBothFloorSymbolsToSeparateEntitiesWithTheSameComponentId) {
    DsdApplication app;
    ProjectInformation project;
    project.building_levels = {{"LVL-0", L"Ground", 0, "A0"}, {"LVL-1", L"First", 4000, "A1"}};
    app.register_project_information(project);
    const auto network = two_level_network();
    app.register_network(network);
    const auto generation = app.prepare_network_generation(network.id, {150, 300, 1});
    const auto span = generation.topology.ducts[1].component_id;
    const auto &representation = generation.geometry.at(span);
    const auto paths = geometry::trace_plan_paths(representation);
    ASSERT_EQ(paths.size(), 6);
    EXPECT_EQ(representation.component_id, span);
    EXPECT_EQ(std::count_if(paths.begin(), paths.end(), [](const auto &path) { return path.closed; }), 2);
    EXPECT_EQ(std::count_if(paths.begin(), paths.end(),
                            [](const auto &path) { return !path.closed && path.edges.size() == 1; }),
              4);
    for (const auto &[id, component] : generation.geometry) {
        const auto component_paths = geometry::trace_plan_paths(component);
        std::size_t total_edges = 0;
        for (const auto &path : component_paths)
            total_edges += path.edges.size();
        EXPECT_EQ(total_edges, component.primitives.size());
        EXPECT_EQ(id, component.component_id);
    }
    EXPECT_TRUE(representation.layout_skeleton.empty()); // No centerline across separate floor plans.
}

TEST(MultiLevelRegistrationTest, AnalysisBuildsTemporaryRiserFittingsAndDoesNotRegister) {
    DsdApplication app;
    ProjectInformation project;
    project.building_levels = {{"LVL-0", L"Ground", 0, "A0"}, {"LVL-1", L"First", 4000, "A1"}};
    app.register_project_information(project);
    auto network = two_level_network();
    ASSERT_TRUE(app.analyze_network(network).ok());
    EXPECT_TRUE(app.registered_networks().empty());
    // The 400 mm span passes preliminary minimum length but cannot fit both elbows.
    project.building_levels[1].elevation_mm = 400;
    app.register_project_information(project);
    network.multi_level->levels[0].floor_elevation_mm = 400;
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(network).ok());
    const auto result = app.analyze_network(network);
    ASSERT_FALSE(result.ok());
    EXPECT_NE(result.issues.front().message.find("riser fittings leave no usable duct length"), std::string::npos);
    EXPECT_THROW(app.register_network(network), std::exception);
    EXPECT_TRUE(app.registered_networks().empty());
}
} // namespace dsd::application::test
