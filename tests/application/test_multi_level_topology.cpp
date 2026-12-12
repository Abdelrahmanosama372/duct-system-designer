#include "multi_level_test_helpers.hpp"
#include "application/multi_level_topology.hpp"
namespace dsd::application::test {
TEST(MultiLevelTopologyTest, OrdersHorizontalAndVerticalDuctsFromFanToTerminal) {
    const auto t=TopologyAnalyzer{}.analyze(two_level_network());
    ASSERT_EQ(t.ducts.size(),3);
    EXPECT_EQ(t.ducts[0].id,"DUCT-001");
    EXPECT_EQ(t.ducts[1].id,"DUCT-003");
    EXPECT_EQ(t.ducts[2].id,"DUCT-002");
    EXPECT_TRUE(std::holds_alternative<VerticalDuctAxis>(t.ducts[1].axis));
    EXPECT_EQ(t.ducts[1].parent,0);
    EXPECT_EQ(t.ducts[2].parent,1);
    ASSERT_EQ(t.air_terminals.size(),1);
    EXPECT_EQ(t.air_terminals[0].upstream_duct,2);
    EXPECT_TRUE(t.air_terminals[0].at_duct_end);
}
TEST(MultiLevelTopologyTest, RejectsUpwardFeedsAndUnassignedDucts) {
    auto n=two_level_network();
    n.root=n.lines.back();
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n),std::invalid_argument);
    n=two_level_network();n.multi_level->levels[0].item_ids.clear();
    EXPECT_THROW(TopologyAnalyzer{}.analyze(n),std::invalid_argument);
}
} // namespace dsd::application::test
