#include "../application/multi_level_test_helpers.hpp"
#include "application/multi_level_model_builder.hpp"
#include "application/reports/report_data.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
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
} // namespace
} // namespace dsd::application::test
