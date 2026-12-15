#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "network_test_helpers.hpp"
#include <numbers>
namespace dsd::application::test {
namespace {
DuctNetwork pressure_network() {
    auto network = draft({path("A", {{0, 0}, {4000, 0}}), path("B", {{4000, 0}, {8000, 0}})});
    network.name = L"Pressure-loss network";
    network.flow_source=NetworkFlowSource::AirTerminals;
    const Metadata values{{"width", "400"},
                          {"height", "200"},
                          {"flow", "1000"},
                          {"elevation", "5000"},
                          {"elevation_reference", "COD"}};
    network.segmented_lines_infos = {{"DUCT-001", {{0, 0}, {4000, 0}}, values, {{"A", 0}}},
                                     {"DUCT-002", {{4000, 0}, {8000, 0}}, values, {{"B", 0}}}};
    network.network_ids_tree.root_id = "DUCT-001";
    auto end = block("T1", L"Terminal", {8000, 0});
    end.rotation = std::numbers::pi / 2;
    auto inline_terminal = block("T2", L"Other terminal", {4000, 0});
    inline_terminal.rotation = std::numbers::pi / 2;
    network.air_terminal_blocks_infos = {
        {"AT-001",
         end,
         {{"flow", "600"}, {"width", "200"}, {"height", "150"}, {"elevation", "1000"}}},
        {"AT-002",
         inline_terminal,
         {{"flow", "400"}, {"width", "250"}, {"height", "150"}, {"elevation", "1500"}}}};
    return network;
}
class NetworkPressureLossTest : public ::testing::Test {
  protected:
    pressureloss::PressureLossTablesManager tables{
        std::filesystem::path{DSD_PRESSURE_LOSS_DATA_DIR} / "config.yaml"};
};
TEST_F(NetworkPressureLossTest, IncludesVerticalConnectionsAndStopsEachRouteAtItsOwnTerminalNeck) {
    DsdApplication application;
    const auto network = pressure_network();
    application.register_network(network);
    const auto snapshot = application.registered_network_record(network.id).model;
    const auto result = application.calculate_network_pressure_loss(network.id, tables);
    EXPECT_EQ(result.network_id, network.id);
    EXPECT_EQ(&result.tree.system(), snapshot->system.get());
    EXPECT_FALSE(application.registered_network_record(network.id).generation);
    const auto routes = result.tree.terminal_routes();
    ASSERT_EQ(routes.size(), 2);
    for (const auto &route : routes) {
        const auto &last = dynamic_cast<const ductsystem::RectangularSheetMetalComponent &>(
            result.tree.component(route.component_ids.back()));
        EXPECT_FALSE(last.plan_visible);
        ASSERT_TRUE(last.elevation);
        EXPECT_DOUBLE_EQ(last.elevation->outlet_cod_mm,
                         route.terminal_id == "AT-001" ? 1000 : 1500);
        const auto *reducer = dynamic_cast<const ductsystem::RectangularReducer *>(&last);
        ASSERT_NE(reducer, nullptr);
        double total = 0;
        std::size_t branch_losses = 0, straight_losses = 0;
        for (auto index : route.node_indices) {
            const auto &loss = result.tree.nodes()[index].loss;
            total += loss.pressure_loss_pa;
            if (loss.flow_path == pressureloss::FlowPath::Branch)
                ++branch_losses;
            if (loss.flow_path == pressureloss::FlowPath::Straight)
                ++straight_losses;
            EXPECT_FALSE(dynamic_cast<const ductsystem::RectangularEndcap *>(
                &result.tree.component(loss.component_id)));
            EXPECT_NEAR(loss.pressure_loss_pa,
                        loss.loss_coefficient * loss.air_density_kg_m3 * loss.velocity_energy_m2_s2,
                        1e-10);
        }
        EXPECT_NEAR(total, route.pressure_loss_pa, 1e-10);
        EXPECT_EQ(branch_losses, route.terminal_id == "AT-002" ? 1 : 0);
        EXPECT_EQ(straight_losses, route.terminal_id == "AT-001" ? 1 : 0);
    }
    EXPECT_GE(result.tree.maximum_pressure_loss(), routes[0].pressure_loss_pa);
    EXPECT_GE(result.tree.maximum_pressure_loss(), routes[1].pressure_loss_pa);
    EXPECT_EQ(application.registered_network_record(network.id).model, snapshot);
}
TEST_F(NetworkPressureLossTest, KeepsTheAnalyzedSnapshotAliveAfterTheNetworkIsDeleted) {
    DsdApplication application;
    application.register_network(pressure_network());
    const auto result = application.calculate_network_pressure_loss("NET-001", tables);
    application.delete_network("NET-001");
    EXPECT_TRUE(application.registered_networks().empty());
    EXPECT_EQ(result.tree.component(0).id, 0);
    EXPECT_EQ(result.tree.terminal_routes().size(), 2);
}
TEST_F(NetworkPressureLossTest, DimensionOnlyRegistrationGivesZeroLossesWhenTheRootHasNoFlow) {
    auto network = pressure_network();
    // Zero-flow inline branches cannot be automatically sized; keep the end terminal.
    network.air_terminal_blocks_infos.resize(1);
    network.flow_source=NetworkFlowSource::ManualDuctFlows;
    for (auto &segment : network.segmented_lines_infos)
        segment.metadata["flow"] = "0";
    for (auto &terminal : network.air_terminal_blocks_infos)
        terminal.metadata["flow"] = "0";
    DsdApplication application;
    application.register_network(network);
    const auto result = application.calculate_network_pressure_loss(network.id, tables);
    EXPECT_DOUBLE_EQ(result.tree.maximum_pressure_loss(), 0);
    for (const auto &node : result.tree.nodes()) {
        EXPECT_DOUBLE_EQ(node.loss.flow_cfm, 0);
        EXPECT_DOUBLE_EQ(node.loss.loss_coefficient, 0);
        EXPECT_DOUBLE_EQ(node.loss.pressure_loss_pa, 0);
    }
}
TEST_F(NetworkPressureLossTest, ExcludesInconsistentNetworksAndRejectsUnsupportedSystemTypes) {
    auto network = pressure_network();
    DsdApplication application;
    application.register_network(network);
    application.update_source_consistency(network.id, {"missing"});
    EXPECT_THROW((void)application.calculate_network_pressure_loss(network.id, tables),
                 std::invalid_argument);
    network.system_type = NetworkSystemType::Return;
    application.register_network(network);
    EXPECT_THROW((void)application.calculate_network_pressure_loss(network.id, tables),
                 std::invalid_argument);
    network.system_type = NetworkSystemType::Exhaust;
    application.register_network(network);
    EXPECT_THROW((void)application.calculate_network_pressure_loss(network.id, tables),
                 std::invalid_argument);
}
TEST_F(NetworkPressureLossTest, RecalculationUsesTheAppliedFittingModelAndReportsItsRevision) {
    DsdApplication application;
    application.register_network(pressure_network());
    const auto first = application.calculate_network_pressure_loss("NET-001", tables);
    application.set_geometry_output_settings("NET-001", {false, L"Duct", L"", 150, 500, 1});
    const auto second = application.calculate_network_pressure_loss("NET-001", tables);
    EXPECT_EQ(first.source_revision, second.source_revision);
    EXPECT_LT(first.model_revision, second.model_revision);
    EXPECT_NE(&first.tree.system(), &second.tree.system());
    EXPECT_DOUBLE_EQ(first.tree.system().config().fittings.reducer_length, 300);
    EXPECT_DOUBLE_EQ(second.tree.system().config().fittings.reducer_length, 500);
}
} // namespace
} // namespace dsd::application::test
