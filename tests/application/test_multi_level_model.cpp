#include "multi_level_test_helpers.hpp"
#include "application/multi_level_model_builder.hpp"
#include "ductsystem/visitors/geometry_3d_constructor.hpp"
#include "../../src/application/src/multi_level_assembly.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
namespace dsd::application::test {
TEST(MultiLevelFloorAssemblyTest, ReusesFloorGeometryAndBuildsActualVerticalDucts) {
    const auto a=detail::assemble_multi_level_floors(two_level_network(),{150,300,1});
    ASSERT_EQ(a.ducts.size(),3);
    const auto& span=dynamic_cast<const ductsystem::RectangularDuct&>(a.ducts[1]->component());
    EXPECT_DOUBLE_EQ(*span.length,4000);
    EXPECT_NEAR(a.model.placements.at(span.id).longitudinal_axis.z,-1,1e-9);
    EXPECT_DOUBLE_EQ(a.model.placements.at(span.id).origin.z,7000);
    EXPECT_DOUBLE_EQ(a.model.topology.air_terminals[0].block.raw_block.insertion.x,0);
    EXPECT_FALSE(a.model.plan_geometry.contains(span.id));
    EXPECT_FALSE(a.model.plan_geometry.empty());
}
TEST(MultiLevelRiserAssemblyTest, ConnectsFloorsWithElbowsAndTrimsPhysicalSpanLength) {
    auto a=detail::assemble_multi_level_floors(two_level_network(),{150,300,1});
    detail::connect_multi_level_risers(a);
    ductsystem::DuctSystem system{"Multi",ductsystem::DuctFittingTree{a.ducts.front()},*a.config};
    EXPECT_EQ(system.preorder_traversal().size(),8);
    const auto& span=dynamic_cast<const ductsystem::RectangularDuct&>(a.ducts[1]->component());
    EXPECT_DOUBLE_EQ(*span.length,3400);
    EXPECT_DOUBLE_EQ(span.elevation->inlet_cod_mm,6700);
    EXPECT_DOUBLE_EQ(span.elevation->outlet_cod_mm,3300);
}
TEST(MultiLevelModelTest, GeneratesOneSharedSystemWithSolidsAndCrossedRiserSymbols) {
    const auto model=MultiLevelNetworkModelBuilder{}.build(two_level_network(),{150,300,1});
    ASSERT_TRUE(model.system);
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system,model.placements};
    EXPECT_NO_THROW(visitor.construct());
    EXPECT_EQ(visitor.representations().size(),model.system->preorder_traversal().size());
    const auto span=model.topology.ducts[1].component_id;
    ASSERT_TRUE(model.plan_geometry.contains(span));
    EXPECT_EQ(model.plan_geometry.at(span).primitives.size(),12);
}
TEST(MultiLevelRegistrationTest, RegistersOneNetworkAndExportsAllSolidsFromItsSharedModel) {
    DsdApplication app;
    ProjectInformation project;
    project.building_levels={{"LVL-0",L"Ground",0,"A0"},{"LVL-1",L"First",4000,"A1"}};
    app.register_project_information(project);
    auto n=two_level_network();
    EXPECT_NO_THROW(app.register_network(n));
    ASSERT_EQ(app.registered_networks().size(),1);
    const auto result=app.prepare_3d_export({n.id});
    EXPECT_FALSE(result.solids.empty());
    EXPECT_TRUE(app.prepare_network_generation(n.id,{150,300,1}).system);
}
TEST(MultiLevelModelTest, AcceptsAbsoluteTerminalElevationsBelowZeroWithoutUsingDrawingZ) {
    auto n=two_level_network();
    for (auto& level:n.multi_level->levels)level.floor_elevation_mm-=8000;
    const auto model=MultiLevelNetworkModelBuilder{}.build(n,{150,300,1});
    ASSERT_EQ(model.topology.air_terminals.size(),1);
    EXPECT_EQ(model.topology.air_terminals[0].absolute_neck_elevation,-7000);
    EXPECT_EQ(model.topology.air_terminals[0].block.metadata.at("elevation"),"1000");
}
} // namespace dsd::application::test
