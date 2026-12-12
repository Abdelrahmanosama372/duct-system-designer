#include "../../src/application/src/multi_level_assembly.hpp"
#include "application/multi_level_model_builder.hpp"
#include "application/network_input_resolver.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/geometry_3d_constructor.hpp"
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
        takeoffs +=
            dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&node->component()) != nullptr;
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
        if (const auto *reducer =
                dynamic_cast<const ductsystem::RectangularReducer *>(&node->component()))
            vertical_reducers +=
                std::abs(model.placements.at(reducer->id).longitudinal_axis.z) > 0.99;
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
    auto n=two_level_network();
    n.multi_level->levels.push_back({"LVL-unused",{},{L"Terminal"},{},10000});
    const auto model=MultiLevelNetworkModelBuilder{}.build(n,{150,300,1});
    const auto id=model.topology.ducts[1].component_id;
    const auto& edge=std::get<geometry::Line>(model.plan_geometry.at(id).primitives[0]);
    const auto& frame=model.placements.at(id);
    EXPECT_NEAR((edge.end.x-edge.start.x)*frame.width_axis.x+(edge.end.y-edge.start.y)*frame.width_axis.y,400,1e-9);
}
TEST(MultiLevelEditingTest, ExcludesHorizontalBranchesWithoutDiscardingRiserConnections) {
    DsdApplication app;
    const auto n=network_with_fan_floor_terminal();
    const auto updated=app.exclude_network_branch(n,"DUCT-004");
    EXPECT_EQ(updated.air_terminal_blocks_infos.size(),1);
    EXPECT_EQ(resolve_network_flows(updated).root,500);
    EXPECT_EQ(updated.multi_level->risers.size(),1);
    EXPECT_THROW(app.exclude_network_branch(n,"DUCT-005"),std::invalid_argument);
}
} // namespace dsd::application::test
