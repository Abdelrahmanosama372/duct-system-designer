#include "../application/multi_level_test_helpers.hpp"
#include "application/multi_level_model_builder.hpp"
#include "application/network_persistence.hpp"
#include "application/reports/report_data.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/visitors/area_calculator.hpp"
#include <set>

namespace dsd::application::test {
namespace {
using namespace reports;
ReportHeader report_header(const DuctNetwork &network) {
    return {{}, network.id, network.name, network.system_type, "2026-12-12"};
}
void save_levels(DsdApplication &app, const DuctNetwork &network) {
    ProjectInformation project;
    for (const auto &level : network.multi_level->levels)
        project.building_levels.push_back(
            {level.level_id, std::wstring(level.level_id.begin(), level.level_id.end()),
             level.floor_elevation_mm, "A0"});
    app.register_project_information(project);
}
TEST(MultiLevelReports, TerminalEndpointsUseTopologyIndicesAfterFloorComponentsAreRenumbered) {
    const auto network = three_level_network();
    const auto model = MultiLevelNetworkModelBuilder{}.build(network, {150, 300, 1});
    const auto endpoints = network_route_endpoints(model);
    ASSERT_EQ(endpoints.size(), 2);
    std::set<std::string> terminals;
    for (const auto &[component, id] : endpoints) {
        terminals.insert(id);
        const auto nodes = model.system->preorder_traversal();
        const auto found = std::find_if(nodes.begin(), nodes.end(), [&](auto *node) {
            return node->component().id == component;
        });
        ASSERT_NE(found, nodes.end());
        EXPECT_TRUE((*found)->children().empty());
    }
    EXPECT_EQ(terminals, (std::set<std::string>{"AT-001", "AT-002"}));
}
TEST(MultiLevelReports, PressureLossTraversesRisersAndStopsAtEachTerminalNeck) {
    const auto network = three_level_network();
    DsdApplication app;
    save_levels(app, network);
    app.register_network(network);
    pressureloss::PressureLossTablesManager tables{std::filesystem::path{DSD_REPORT_SOURCE_DIR} /
                                                   "data/pressure_loss/config.yaml"};
    const auto loss = app.calculate_network_pressure_loss(network.id, tables);
    const auto &model = *app.registered_network_record(network.id).model;
    const auto data = PressureLossReport2Generator{}.generate(model, loss, report_header(network));
    ASSERT_EQ(data.routes.size(), 2);
    EXPECT_TRUE(data.routes.front().maximum_loss);
    for (const auto &route : data.routes) {
        double sum = 0;
        bool incoming_span = false, outgoing_span = false, branch = false, straight = false;
        for (const auto &row : route.rows) {
            sum += row.loss_pa;
            incoming_span |= row.section_id == "DUCT-003";
            outgoing_span |= row.section_id == "DUCT-005";
            branch |= row.flow_path == pressureloss::FlowPath::Branch;
            straight |= row.flow_path == pressureloss::FlowPath::Straight;
            EXPECT_FALSE(row.section_id.empty());
            EXPECT_FALSE(dynamic_cast<const ductsystem::RectangularEndcap *>(
                &loss.tree.component(row.component_id)));
        }
        EXPECT_TRUE(incoming_span);
        EXPECT_EQ(outgoing_span, route.terminal_id == "AT-001");
        EXPECT_EQ(branch, route.terminal_id == "AT-002");
        EXPECT_EQ(straight, route.terminal_id == "AT-001");
        EXPECT_NEAR(sum, route.total_loss_pa, 1e-10);
    }
}
TEST(MultiLevelReports, WeightSheetsIncludeTrimmedRisersAndHiddenTerminalConnectionsInPreorder) {
    const auto network = two_level_network();
    const auto model = MultiLevelNetworkModelBuilder{}.build(network, {150, 300, 1});
    const auto ducts = DuctWeightReportGenerator{}.generate(model, report_header(network));
    const auto fittings =
        DuctFittingWeightReportGenerator{}.generate(model, report_header(network));
    ASSERT_EQ(ducts.rows.size(), 4);
    ASSERT_EQ(fittings.rows.size(), 4);
    const auto span = model.topology.ducts[1].component_id;
    const auto found = std::find_if(ducts.rows.begin(), ducts.rows.end(),
                                    [&](const auto &row) { return row.component_id == span; });
    ASSERT_NE(found, ducts.rows.end());
    EXPECT_DOUBLE_EQ(found->length_m, 3.4); // Physical span after two 300 mm elbow setbacks.
    EXPECT_DOUBLE_EQ(found->width_mm, 400);
    EXPECT_DOUBLE_EQ(found->height_mm, 200);
    std::vector<int> expected;
    std::set<int> fitting_ids;
    ductsystem::AreaCalculatorVisitor area{model.system->config().fittings};
    for (const auto *node : model.system->preorder_traversal()) {
        const auto &component = node->component();
        if (dynamic_cast<const ductsystem::RectangularDuct *>(&component))
            expected.push_back(component.id);
        else {
            fitting_ids.insert(component.id);
            component.accept(static_cast<ductsystem::SheetMetalComponentConstVisitor &>(area));
            const auto row =
                std::find_if(fittings.rows.begin(), fittings.rows.end(),
                             [&](const auto &r) { return r.component_id == component.id; });
            ASSERT_NE(row, fittings.rows.end());
            EXPECT_DOUBLE_EQ(row->area_m2, area.area_m2());
            EXPECT_DOUBLE_EQ(row->largest_side_mm, 400);
        }
    }
    std::vector<int> actual;
    for (const auto &row : ducts.rows)
        actual.push_back(row.component_id);
    EXPECT_EQ(actual, expected);
    EXPECT_EQ(fitting_ids.size(), fittings.rows.size());
}
TEST(MultiLevelReports, FormatOneSelectsTheLongestPhysicalRouteAcrossFloors) {
    auto network = three_level_network();
    network.segmented_lines_infos[2].raw_line.end = {-1000, 0};
    network.lines[2].vertices.back() = {-1000, 0};
    network.air_terminal_blocks_infos[1].raw_block = block("E", L"Terminal", {-1000, 0});
    const auto model = MultiLevelNetworkModelBuilder{}.build(network, {150, 300, 1});
    const auto report = PressureLossReport1Generator{}.generate(model, report_header(network));
    EXPECT_EQ(report.terminal_id, "AT-002");
    EXPECT_EQ(report.supply_grilles, 1);
    EXPECT_EQ(report.return_grilles, 0);
    const auto span_id = [&](const char *id) {
        return std::find_if(model.topology.ducts.begin(), model.topology.ducts.end(),
                            [&](const auto &duct) { return duct.id == id; })
            ->component_id;
    };
    std::set<int> included;
    double length = 0;
    for (const auto &section : report.sections) {
        included.insert(section.component_id);
        length += section.length_m;
    }
    EXPECT_TRUE(included.contains(span_id("DUCT-003")));
    EXPECT_FALSE(included.contains(span_id("DUCT-005")));
    EXPECT_NEAR(report.route_length_m, length, 1e-10);
}
TEST(MultiLevelReports, StraightTakeoffLossUsesTheContinuingShaftDimensionsAndCommonSectionId) {
    auto network = three_level_network();
    auto &inputs = network.multi_level->risers[0].spans[1].inputs;
    inputs["width"] = "350";
    inputs["height"] = "150";
    DsdApplication app;
    save_levels(app, network);
    app.register_network(network);
    pressureloss::PressureLossTablesManager tables{std::filesystem::path{DSD_REPORT_SOURCE_DIR} /
                                                   "data/pressure_loss/config.yaml"};
    const auto calculation = app.calculate_network_pressure_loss(network.id, tables);
    const auto &model = *app.registered_network_record(network.id).model;
    const auto report =
        PressureLossReport2Generator{}.generate(model, calculation, report_header(network));
    bool found = false;
    for (const auto &route : report.routes)
        for (const auto &row : route.rows)
            if (row.flow_path == pressureloss::FlowPath::Straight) {
                found = true;
                EXPECT_EQ(route.terminal_id, "AT-001");
                EXPECT_EQ(row.section_id, "DUCT-003");
                EXPECT_DOUBLE_EQ(row.width_mm, 350);
                EXPECT_DOUBLE_EQ(row.height_mm, 150);
            }
    EXPECT_TRUE(found);
}
TEST(MultiLevelReports, FanFloorTerminalsAndIndependentRisersKeepDistinctPressureLossRoutes) {
    for (const auto &network : {network_with_fan_floor_terminal(), two_riser_network()}) {
        DsdApplication app;
        save_levels(app, network);
        app.register_network(network);
        pressureloss::PressureLossTablesManager tables{
            std::filesystem::path{DSD_REPORT_SOURCE_DIR} / "data/pressure_loss/config.yaml"};
        const auto loss = app.calculate_network_pressure_loss(network.id, tables);
        const auto &model = *app.registered_network_record(network.id).model;
        const auto report =
            PressureLossReport2Generator{}.generate(model, loss, report_header(network));
        ASSERT_EQ(report.routes.size(), 2);
        EXPECT_TRUE(report.routes.front().maximum_loss);
        for (const auto &route : report.routes) {
            bool first_riser = false, second_riser = false;
            for (const auto &row : route.rows) {
                first_riser |= row.section_id == "DUCT-003";
                second_riser |= row.section_id == "DUCT-007";
            }
            EXPECT_EQ(first_riser, route.terminal_id == "AT-001");
            EXPECT_EQ(second_riser,
                      network.multi_level->risers.size() == 2 && route.terminal_id == "AT-002");
        }
    }
}
TEST(MultiLevelReports, ReopenedNetworkReproducesPhysicalLengthsAndPressureLossRoutes) {
    const auto network = three_level_network();
    DsdApplication app;
    save_levels(app, network);
    app.register_network(network);
    pressureloss::PressureLossTablesManager tables{std::filesystem::path{DSD_REPORT_SOURCE_DIR} /
                                                   "data/pressure_loss/config.yaml"};
    const auto original_loss = app.calculate_network_pressure_loss(network.id, tables);
    const auto& original = *app.registered_network_record(network.id).model;
    const auto original_route = PressureLossReport1Generator{}.generate(original, report_header(network));
    const auto original_weight = DuctWeightReportGenerator{}.generate(original, report_header(network));
    persistence::NetworkRecord record;
    record.registered = app.registered_network_record(network.id);
    auto saved = persistence::NetworkRecordCodec::decode_network(
        persistence::NetworkRecordCodec::encode_network(record));
    app.restore_networks({saved.registered});
    const auto loss = app.calculate_network_pressure_loss(network.id, tables);
    const auto& model = *app.registered_network_record(network.id).model;
    const auto route = PressureLossReport1Generator{}.generate(model, report_header(network));
    const auto weight = DuctWeightReportGenerator{}.generate(model, report_header(network));
    EXPECT_EQ(route.terminal_id, original_route.terminal_id);
    EXPECT_DOUBLE_EQ(route.route_length_m, original_route.route_length_m);
    ASSERT_EQ(weight.rows.size(), original_weight.rows.size());
    for (std::size_t i = 0; i < weight.rows.size(); ++i) {
        EXPECT_EQ(weight.rows[i].component_id, original_weight.rows[i].component_id);
        EXPECT_DOUBLE_EQ(weight.rows[i].length_m, original_weight.rows[i].length_m);
    }
    const auto report = PressureLossReport2Generator{}.generate(model, loss, report_header(network));
    const auto expected = PressureLossReport2Generator{}.generate(original, original_loss, report_header(network));
    ASSERT_EQ(report.routes.size(), expected.routes.size());
    for (std::size_t i = 0; i < report.routes.size(); ++i) {
        EXPECT_EQ(report.routes[i].terminal_id, expected.routes[i].terminal_id);
        EXPECT_DOUBLE_EQ(report.routes[i].total_loss_pa, expected.routes[i].total_loss_pa);
    }
}
} // namespace
} // namespace dsd::application::test
