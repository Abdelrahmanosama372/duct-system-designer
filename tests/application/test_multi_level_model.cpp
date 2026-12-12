#include "multi_level_test_helpers.hpp"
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
} // namespace dsd::application::test
