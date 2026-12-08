#include "application/network_input_resolver.hpp"
#include "application/network_model_builder.hpp"
#include "application/network_persistence.hpp"
#include "application/network_properties.hpp"
#include "application/reports/report_data.hpp"
#include "network_test_helpers.hpp"

namespace dsd::application::test {
namespace {
class NetworkFlowSourceTest : public ::testing::Test {
  protected:
    DsdApplication app;
    DuctNetwork network() {
        auto input = draft({path("A", {{0, 0}, {2000, 0}}), path("B", {{2000, 0}, {4000, 0}})});
        input.name = L"Flow source network";
        input.flow_source = NetworkFlowSource::AirTerminals;
        input.air_terminal_block_names = {L"Terminal"};
        auto result = app.prepare_network(
            input, {block("END", L"Terminal", {4000, 0}), block("INLINE", L"Terminal", {2000, 0})});
        for (auto &segment : result.segmented_lines_infos)
            segment.metadata = {
                {"flow", segment.id == result.network_ids_tree.root_id ? "800" : "500"},
                {"width", "400"},
                {"height", "200"},
                {"elevation", "5000"},
                {"elevation_reference", "COD"}};
        for (auto &terminal : result.air_terminal_blocks_infos)
            terminal.metadata = {{"flow", terminal.raw_block.source_id == "END" ? "300" : "200"},
                                 {"width", "200"},
                                 {"height", "150"},
                                 {"face_size", "400x400"},
                                 {"elevation", "1000"}};
        return result;
    }
    auto terminal_id(const DuctNetwork &n, const std::string &source) {
        for (const auto &item : n.air_terminal_blocks_infos)
            if (item.raw_block.source_id == source)
                return item.id;
        throw std::logic_error("Missing fixture terminal");
    }
};
TEST_F(NetworkFlowSourceTest, NewNetworksDefaultToAirTerminals) {
    EXPECT_EQ(DuctNetwork{}.flow_source, NetworkFlowSource::AirTerminals);
}
TEST_F(NetworkFlowSourceTest, CalculatedFlowsAreSharedByPropertiesLabelsTotalsAndTheModel) {
    const auto value = network();
    const auto before = value.segmented_lines_infos;
    const auto flows = resolve_network_flows(value);
    ASSERT_TRUE(flows.complete());
    ASSERT_TRUE(flows.root);
    EXPECT_DOUBLE_EQ(*flows.root, 500);
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-001").at("flow"),
              "500");
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-002").at("flow"),
              "300");
    const auto labels = app.create_visualization_texts(value, {true, false, false});
    ASSERT_GE(labels.size(), 2);
    EXPECT_EQ(labels[0].lines.front(), "500 cfm");
    EXPECT_EQ(labels[1].lines.front(), "300 cfm");
    app.register_network(value);
    const auto &topology = app.registered_network_record(value.id).model->topology;
    EXPECT_DOUBLE_EQ(topology.ducts[0].flow, 500);
    EXPECT_DOUBLE_EQ(topology.ducts[1].flow, 300);
    EXPECT_DOUBLE_EQ(network_total_flow(value), 500);
    for (std::size_t i = 0; i < before.size(); ++i)
        EXPECT_EQ(value.segmented_lines_infos[i].metadata, before[i].metadata);
}
TEST_F(NetworkFlowSourceTest, ManualModeReloadsItsOwnInputsAndIgnoresTerminalDemand) {
    auto value = network();
    auto topology = TopologyAnalyzer{}.analyze(value);
    const NetworkInputResolver resolver;
    ASSERT_TRUE(resolver.resolve_flows(value, topology));
    EXPECT_DOUBLE_EQ(topology.ducts[0].flow, 500);
    set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows);
    ASSERT_TRUE(resolver.resolve_flows(value, topology));
    EXPECT_DOUBLE_EQ(topology.ducts[0].flow, 800);
    EXPECT_DOUBLE_EQ(topology.ducts[1].flow, 500);
    app.register_network(value);
    EXPECT_DOUBLE_EQ(app.registered_network_record(value.id).model->topology.ducts[0].flow, 800);
}
TEST_F(NetworkFlowSourceTest, ManualTotalUsesTheActualFreeEndpointOfTheRootPolyline) {
    auto input = draft({path("P", {{2000, 0}, {0, 0}, {0, 2000}})});
    input.air_terminal_block_names = {L"Terminal"};
    auto value = app.prepare_network(input, {block("END", L"Terminal", {2000, 0})});
    value.segmented_lines_infos[0].metadata["flow"] = "200";
    value.segmented_lines_infos[1].metadata["flow"] = "300";
    EXPECT_EQ(value.network_ids_tree.root_id, "DUCT-001");
    EXPECT_EQ(TopologyAnalyzer{}.analyze(value).ducts.front().id, "DUCT-002");
    ASSERT_TRUE(resolve_network_flows(value).root);
    EXPECT_DOUBLE_EQ(*resolve_network_flows(value).root, 300);
}

TEST_F(NetworkFlowSourceTest, CalculatedFlowCannotBeOverwrittenBySingleOrBatchEdits) {
    auto value = network();
    const auto before = value.segmented_lines_infos;
    EXPECT_THROW(update_network_item_metadata(value, NetworkItemType::Segment, "DUCT-001",
                                              {{"flow", "900"}}),
                 std::invalid_argument);
    EXPECT_THROW(update_network_items_metadata(value, NetworkItemType::Segment,
                                               {"DUCT-001", "DUCT-002"},
                                               {{"flow", "900"}, {"width", "500"}}),
                 std::invalid_argument);
    EXPECT_EQ(value.segmented_lines_infos[0].metadata, before[0].metadata);
    EXPECT_EQ(value.segmented_lines_infos[1].metadata, before[1].metadata);
    EXPECT_NO_THROW(update_network_items_metadata(value, NetworkItemType::Segment,
                                                  {"DUCT-001", "DUCT-002"}, {{"width", "450"}}));
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-002").at("flow"),
              "300");
}
TEST_F(NetworkFlowSourceTest, TerminalEditsRefreshFlowsWithoutWaitingForFullAnalysis) {
    auto value = network();
    const auto end = terminal_id(value, "END");
    update_network_item_metadata(value, NetworkItemType::AirTerminal, end, {{"flow", "450"}});
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-001").at("flow"),
              "650");
    EXPECT_EQ(app.create_visualization_texts(value, {true, false, false})[1].lines.front(),
              "450 cfm");
    // Missing neck sizes/elevations fail analysis, but do not hide valid airflow.
    value.air_terminal_blocks_infos[0].metadata.erase("width");
    value.air_terminal_blocks_infos[0].metadata.erase("elevation");
    EXPECT_FALSE(app.analyze_network(value).ok());
    EXPECT_DOUBLE_EQ(*resolve_network_flows(value).root, 650);
}
TEST_F(NetworkFlowSourceTest, IncompleteTerminalDemandNeverFallsBackToStoredManualValues) {
    auto value = network();
    update_network_item_metadata(value, NetworkItemType::AirTerminal, terminal_id(value, "END"),
                                 {{"flow", "0"}});
    const auto flows = resolve_network_flows(value);
    EXPECT_FALSE(flows.complete());
    EXPECT_FALSE(flows.root);
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-001").at("flow"),
              "Unresolved");
    EXPECT_EQ(app.create_visualization_texts(value, {true, false, false})[0].lines.front(),
              "Unresolved");
    EXPECT_FALSE(app.analyze_network(value).ok());
    EXPECT_THROW(app.register_network(value), std::invalid_argument);
    EXPECT_THROW((void)NetworkModelBuilder{}.build(value, {150, 300, 1.5}), std::invalid_argument);
}
TEST_F(NetworkFlowSourceTest, SwitchingCanCopyCalculatedInputsOrKeepPreviousManualInputs) {
    auto value = network();
    set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows, false);
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-001").at("flow"),
              "800");
    EXPECT_DOUBLE_EQ(network_total_flow(value), 800);
    update_network_items_metadata(value, NetworkItemType::Segment, {"DUCT-001", "DUCT-002"},
                                  {{"flow", "900"}});
    set_network_flow_source(value, NetworkFlowSource::AirTerminals);
    EXPECT_EQ(read_network_item_metadata(value, NetworkItemType::Segment, "DUCT-001").at("flow"),
              "500");
    set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows, false);
    EXPECT_EQ(value.segmented_lines_infos[0].metadata.at("flow"), "900");
    set_network_flow_source(value, NetworkFlowSource::AirTerminals);
    set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows, true);
    EXPECT_EQ(value.segmented_lines_infos[0].metadata.at("flow"), "500");
    EXPECT_EQ(value.segmented_lines_infos[1].metadata.at("flow"), "300");
    EXPECT_EQ(value.segmented_lines_vis_rectangles[0].metadata.at("flow"), "500");
}
TEST_F(NetworkFlowSourceTest, CopyingUnresolvedFlowsAndInvalidModesLeaveTheNetworkUnchanged) {
    auto value = network();
    value.air_terminal_blocks_infos[0].metadata["flow"] = "0";
    EXPECT_THROW(set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows, true),
                 std::invalid_argument);
    EXPECT_THROW(set_network_flow_source(value, static_cast<NetworkFlowSource>(99)),
                 std::invalid_argument);
    EXPECT_EQ(value.flow_source, NetworkFlowSource::AirTerminals);
    EXPECT_EQ(value.segmented_lines_infos[0].metadata.at("flow"), "800");
}
TEST_F(NetworkFlowSourceTest, BranchExclusionRefreshesTerminalDerivedUpstreamFlow) {
    auto value = network();
    value = app.exclude_network_branch(value, "DUCT-002");
    ASSERT_TRUE(resolve_network_flows(value).root);
    EXPECT_DOUBLE_EQ(*resolve_network_flows(value).root, 200);
    EXPECT_EQ(app.create_visualization_texts(value, {true, false, false})[0].lines.front(),
              "200 cfm");
}
TEST_F(NetworkFlowSourceTest, ManualNetworksWithoutTerminalsCanRegisterAndProduceAllReportData) {
    auto value = network();
    set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows);
    value.air_terminal_blocks_infos.clear();
    value.air_terminals_blocks_vis_rectangles.clear();
    // Keep a consistent manual flow along this uninterrupted run.
    for (auto &segment : value.segmented_lines_infos)
        segment.metadata["flow"] = "800";
    ASSERT_TRUE(app.analyze_network(value).ok());
    app.register_network(value);
    const auto &model = *app.registered_network_record(value.id).model;
    EXPECT_DOUBLE_EQ(model.topology.ducts[0].flow, 800);
    const reports::ReportHeader header{{}, value.id, value.name, value.system_type, "2026-12-08"};
    EXPECT_EQ(reports::DuctWeightReportGenerator{}.generate(model, header).rows.size(), 2);
    EXPECT_NO_THROW((void)reports::DuctFittingWeightReportGenerator{}.generate(model, header));
    const auto first = reports::PressureLossReport1Generator{}.generate(model, header);
    EXPECT_EQ(first.terminal_id, "DUCT-002");
    EXPECT_EQ(first.supply_grilles, 0);
    EXPECT_EQ(first.return_grilles, 0);
    dsd::pressureloss::PressureLossTablesManager tables{
        std::filesystem::path{DSD_PRESSURE_LOSS_DATA_DIR} / "config.yaml"};
    const auto pressure = app.calculate_network_pressure_loss(value.id, tables);
    ASSERT_EQ(pressure.tree.terminal_routes().size(), 1);
    EXPECT_GT(pressure.tree.maximum_pressure_loss(), 0);
    const auto second = reports::PressureLossReport2Generator{}.generate(model, pressure, header);
    ASSERT_EQ(second.routes.size(), 1);
    EXPECT_EQ(second.routes[0].terminal_id, "DUCT-002");
}
TEST_F(NetworkFlowSourceTest, ManualModeStillAllowsDimensionOnlyWeightAndGeometryWorkflows) {
    auto value = network();
    set_network_flow_source(value, NetworkFlowSource::ManualDuctFlows);
    value.air_terminal_blocks_infos.clear();
    for (auto &segment : value.segmented_lines_infos)
        segment.metadata["flow"] = "0";
    EXPECT_TRUE(app.analyze_network(value).ok());
    EXPECT_NO_THROW(app.register_network(value));
}
TEST_F(NetworkFlowSourceTest, SavedNetworksRetainTheirModeAndManualInputs) {
    for (const auto mode : {NetworkFlowSource::AirTerminals, NetworkFlowSource::ManualDuctFlows}) {
        persistence::NetworkRecord record;
        record.registered.network = network();
        set_network_flow_source(record.registered.network, mode);
        const auto restored = persistence::NetworkRecordCodec::decode_network(
            persistence::NetworkRecordCodec::encode_network(record));
        EXPECT_EQ(restored.registered.network.flow_source, mode);
        EXPECT_EQ(restored.registered.network.segmented_lines_infos[0].metadata.at("flow"), "800");
    }
}
} // namespace
} // namespace dsd::application::test
