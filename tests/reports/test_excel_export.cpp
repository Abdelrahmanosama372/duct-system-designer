#include "../application/network_test_helpers.hpp"
#include "../application/multi_level_test_helpers.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "reports/excel_exporter.hpp"
#include "reports/report_manager.hpp"
#include <OpenXLSX.hpp>
#include <chrono>
#include <fstream>
#include <numbers>
#include <pugixml.hpp>

namespace {
using namespace dsd::application;
using namespace dsd::application::reports;
using namespace dsd::application::test;
const auto source = std::filesystem::path{DSD_REPORT_SOURCE_DIR};

DuctNetwork network() {
    auto value = draft({path("A", {{0, 0}, {4000, 0}}), path("B", {{4000, 0}, {8000, 0}})});
    value.name = L"Report network";
    value.flow_source = NetworkFlowSource::AirTerminals;
    Metadata metadata{{"width", "400"},
                      {"height", "200"},
                      {"flow", "1000"},
                      {"elevation", "5000"},
                      {"elevation_reference", "COD"}};
    value.segmented_lines_infos = {{"DUCT-001", {{0, 0}, {4000, 0}}, metadata, {{"A", 0}}},
                                   {"DUCT-002", {{4000, 0}, {8000, 0}}, metadata, {{"B", 0}}}};
    value.network_ids_tree.root_id = "DUCT-001";
    auto end = block("T1", L"Terminal", {8000, 0});
    end.rotation = std::numbers::pi / 2;
    auto inline_terminal = block("T2", L"Other terminal", {4000, 0});
    inline_terminal.rotation = std::numbers::pi / 2;
    value.air_terminal_blocks_infos = {
        {"AT-001",
         end,
         {{"flow", "600"}, {"width", "200"}, {"height", "150"}, {"elevation", "1000"}}},
        {"AT-002",
         inline_terminal,
         {{"flow", "400"}, {"width", "250"}, {"height", "150"}, {"elevation", "1500"}}}};
    return value;
}
ReportHeader header() {
    return {{}, "NET-001", L"Report network", NetworkSystemType::Supply, "2026-12-06"};
}

struct ExcelReports : testing::Test {
    std::filesystem::path directory =
        std::filesystem::temp_directory_path() /
        ("dsd-reports-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    DsdApplication app;
    void SetUp() override {
        std::filesystem::create_directory(directory);
        app.register_network(network());
    }
    void TearDown() override {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }
    const NetworkModel &model() const { return *app.registered_network_record("NET-001").model; }
    dsd::reports::ReportRequest request(std::vector<ReportType> types) const {
        return {{"NET-001"}, std::move(types), directory, false};
    }
};

std::string part(OpenXLSX::XLZipArchive &zip, const char *path) { return zip.getEntry(path); }
void load(pugi::xml_document &doc, const std::string &text) {
    ASSERT_TRUE(doc.load_string(text.c_str()));
}
std::string sheet_path(OpenXLSX::XLZipArchive &zip, const std::string &name) {
    pugi::xml_document book, rels;
    load(book, part(zip, "xl/workbook.xml"));
    load(rels, part(zip, "xl/_rels/workbook.xml.rels"));
    for (auto sheet : book.document_element().child("sheets").children("sheet"))
        if (name == sheet.attribute("name").value())
            for (auto rel : rels.document_element().children("Relationship"))
                if (std::string(sheet.attribute("r:id").value()) == rel.attribute("Id").value())
                    return "xl/" + std::string(rel.attribute("Target").value());
    throw std::runtime_error("Report sheet not found: " + name);
}
pugi::xml_node cell(pugi::xml_document &doc, const char *address) {
    for (auto row : doc.document_element().child("sheetData").children("row"))
        for (auto value : row.children("c"))
            if (std::string(address) == value.attribute("r").value())
                return value;
    return {};
}

TEST_F(ExcelReports, WeightsUsePreorderPhysicalLengthsIncludingHiddenDuctsAndFittings) {
    const auto ducts = DuctWeightReportGenerator{}.generate(model(), header());
    const auto fittings = DuctFittingWeightReportGenerator{}.generate(model(), header());
    std::size_t index = 0;
    bool hidden = false;
    for (const auto *node : model().system->preorder_traversal())
        if (const auto *duct =
                dynamic_cast<const dsd::ductsystem::RectangularDuct *>(&node->component())) {
            ASSERT_LT(index, ducts.rows.size());
            const auto &row = ducts.rows[index++];
            EXPECT_EQ(row.component_id, duct->id);
            EXPECT_DOUBLE_EQ(row.length_m, *duct->length / 1000);
            EXPECT_DOUBLE_EQ(row.width_mm, *duct->width);
            hidden |= !duct->plan_visible;
        }
    EXPECT_EQ(index, ducts.rows.size());
    EXPECT_TRUE(hidden);
    EXPECT_FALSE(fittings.rows.empty());
    for (const auto &row : fittings.rows) {
        EXPECT_GT(row.area_m2, 0);
        EXPECT_GT(row.largest_side_mm, 0);
    }
    EXPECT_EQ(ducts.rows.size() + fittings.rows.size(),
              model().system->preorder_traversal().size());
}

TEST_F(ExcelReports, FormatOneChoosesLongestPhysicalTerminalRouteAndCountsOneGrille) {
    const auto data = PressureLossReport1Generator{}.generate(model(), header());
    EXPECT_EQ(data.terminal_id, "AT-001");
    EXPECT_GT(data.route_length_m, 8);
    EXPECT_EQ(data.supply_grilles, 1);
    EXPECT_EQ(data.return_grilles, 0);
    double length = 0;
    int contractions = 0, elbows = 0;
    for (const auto &section : data.sections) {
        length += section.length_m;
        contractions += section.fittings[static_cast<unsigned>(FittingCount::Contraction)];
        elbows += section.fittings[static_cast<unsigned>(FittingCount::Elbow90)];
    }
    EXPECT_DOUBLE_EQ(length, data.route_length_m);
    EXPECT_EQ(contractions, 1);
    EXPECT_EQ(elbows, 1);
    auto return_header = header();
    return_header.system_type = NetworkSystemType::Return;
    const auto returning = PressureLossReport1Generator{}.generate(model(), return_header);
    EXPECT_EQ(returning.return_grilles, 1);
    EXPECT_EQ(returning.supply_grilles, 0);
}

TEST_F(ExcelReports, FormatTwoIncludesAllTerminalRoutesWithTheMaximumFirstAndPressureInPascals) {
    dsd::pressureloss::PressureLossTablesManager tables{source / "data/pressure_loss/config.yaml"};
    const auto calculation = app.calculate_network_pressure_loss("NET-001", tables);
    const auto data = PressureLossReport2Generator{}.generate(model(), calculation, header());
    ASSERT_EQ(data.routes.size(), 2);
    EXPECT_TRUE(data.routes.front().maximum_loss);
    EXPECT_EQ(data.routes.front().terminal_id,
              calculation.tree.maximum_pressure_route().terminal_id);
    for (const auto &route : data.routes) {
        double total = 0;
        for (const auto &row : route.rows) {
            EXPECT_FALSE(dynamic_cast<const dsd::ductsystem::RectangularEndcap *>(
                &calculation.tree.component(row.component_id)));
            total += row.loss_pa;
            EXPECT_NEAR(row.loss_pa, row.coefficient * row.velocity_pressure_pa, 1e-10);
            EXPECT_FALSE(row.section_id.empty());
        }
        EXPECT_NEAR(total, route.total_loss_pa, 1e-10);
    }
}

TEST_F(ExcelReports, ExportPreservesOpaqueTemplatePartsAndWritesAllFourSheets) {
    const auto result = dsd::reports::ReportManager{source / "data"}.export_reports(
        app, request({ReportType::DuctWeight, ReportType::DuctFittingWeight,
                      ReportType::PressureLoss1, ReportType::PressureLoss2}));
    ASSERT_EQ(result.files.size(), 1);
    OpenXLSX::XLZipArchive original, output;
    original.open((source / "data/reports/system_reports.xlsm").string());
    output.open(result.files.front().string());
    for (const auto *name :
         {"xl/vbaProject.bin", "xl/styles.xml", "xl/sharedStrings.xml", "xl/worksheets/sheet1.xml",
          "xl/worksheets/sheet2.xml", "xl/worksheets/sheet10.xml"})
        EXPECT_EQ(part(original, name), part(output, name)) << name;
    pugi::xml_document book;
    load(book, part(output, "xl/workbook.xml"));
    unsigned visible = 0;
    for (auto sheet : book.document_element().child("sheets").children("sheet"))
        if (!sheet.attribute("state") || std::string(sheet.attribute("state").value()) == "visible")
            ++visible;
    EXPECT_EQ(visible, 4);
    const auto active = book.document_element()
                            .child("bookViews")
                            .child("workbookView")
                            .attribute("activeTab")
                            .as_uint();
    EXPECT_GE(active, 12);
    pugi::xml_document weight;
    load(weight, output.getEntry(sheet_path(output, "NET-001 Ducts 1")));
    const auto ducts = DuctWeightReportGenerator{}.generate(model(), header());
    EXPECT_DOUBLE_EQ(cell(weight, "B21").child("v").text().as_double(), ducts.rows[0].width_mm);
    EXPECT_DOUBLE_EQ(cell(weight, "D21").child("v").text().as_double(), ducts.rows[0].length_m);
    EXPECT_TRUE(cell(weight, "I21").child("f"));
    EXPECT_FALSE(cell(weight, "I21").child("v")); // Formula stays in the supplied template.
    const auto weight_path = std::filesystem::path(sheet_path(output, "NET-001 Ducts 1"));
    pugi::xml_document controls;
    load(controls, output.getEntry((weight_path.parent_path() / "_rels" /
                                    (weight_path.filename().string() + ".rels"))
                                       .generic_string()));
    bool copied_drawing = false;
    for (auto rel : controls.document_element().children("Relationship")) {
        const auto target = (weight_path.parent_path() / rel.attribute("Target").value())
                                .lexically_normal()
                                .generic_string();
        EXPECT_TRUE(output.hasEntry(target)) << target;
        if (std::string(rel.attribute("Type").value()).ends_with("/drawing")) {
            EXPECT_NE(target, "xl/drawings/drawing1.xml");
            EXPECT_EQ(output.getEntry(target), original.getEntry("xl/drawings/drawing1.xml"));
            copied_drawing = true;
        }
    }
    EXPECT_TRUE(copied_drawing);
    pugi::xml_document pressure;
    load(pressure, output.getEntry(sheet_path(output, "NET-001 Pressure 1")));
    const auto data = PressureLossReport1Generator{}.generate(model(), header());
    EXPECT_EQ(cell(pressure, "F48").child("v").text().as_int(), 1);
    EXPECT_EQ(cell(pressure, "F49").child("v").text().as_int(), 0);
    EXPECT_DOUBLE_EQ(cell(pressure, "C17").child("v").text().as_double(),
                     data.sections.front().length_m);
    const auto last = 2 + data.sections.size();
    for (auto row : pressure.document_element().child("sheetData").children("row"))
        if (row.attribute("r").as_uint() >= 14 && row.attribute("r").as_uint() <= 41)
            EXPECT_LE(std::distance(row.children("c").begin(), row.children("c").end()),
                      static_cast<long>(last + 2));
    EXPECT_STREQ(cell(pressure, "Q48").child("f").text().get(), "G59");
    EXPECT_TRUE(cell(pressure,
                     "P44")); // Summary block was not deleted with unused duct columns.
    pugi::xml_document pressure2;
    load(pressure2, output.getEntry(sheet_path(output, "NET-001 Pressure 2")));
    EXPECT_NE(std::string(cell(pressure2, "A21").child("is").child("t").text().get())
                  .find("Maximum pressure-loss route"),
              std::string::npos);
}

TEST_F(ExcelReports, WeightOverflowCreatesContinuationSheetsWithoutLosingRows) {
    DuctWeightReportData data{header(), {}};
    for (int i = 0; i < 113; ++i)
        data.rows.push_back({i, 400, 200, static_cast<double>(i + 1)});
    const auto destination = directory / "overflow.xlsm";
    dsd::reports::ExcelExporter{}.export_workbook(source / "data/reports/system_reports.xlsm",
                                                  destination, {data});
    OpenXLSX::XLZipArchive output;
    output.open(destination.string());
    pugi::xml_document book;
    load(book, part(output, "xl/workbook.xml"));
    std::vector<std::string> pages;
    for (auto sheet : book.document_element().child("sheets").children("sheet"))
        if (!sheet.attribute("state"))
            pages.push_back(sheet.attribute("name").value());
    ASSERT_EQ(pages.size(), 2);
    pugi::xml_document second;
    load(second, output.getEntry(sheet_path(output, pages[1])));
    EXPECT_DOUBLE_EQ(cell(second, "D21").child("v").text().as_double(), 113);
    EXPECT_FALSE(cell(second, "D22").child("v"));
}

TEST_F(ExcelReports, ExistingOutputsAreNotOverwrittenAndNonSupplyFormatTwoIsOmitted) {
    auto value = network();
    value.system_type = NetworkSystemType::Return;
    app.register_network(value);
    const auto result = dsd::reports::ReportManager{source / "data"}.export_reports(
        app, request({ReportType::DuctWeight, ReportType::PressureLoss2}));
    EXPECT_EQ(result.files.size(), 1);
    EXPECT_EQ(result.notes.size(), 1);
    const auto size = std::filesystem::file_size(result.files.front());
    EXPECT_THROW((void)dsd::reports::ReportManager{source / "data"}.export_reports(
                     app, request({ReportType::DuctWeight})),
                 std::invalid_argument);
    EXPECT_EQ(std::filesystem::file_size(result.files.front()), size);
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(directory),
                            std::filesystem::directory_iterator{}),
              1);
}

TEST_F(ExcelReports, InconsistentNetworkDoesNotCreateAnyWorkbook) {
    app.update_source_consistency("NET-001", {"A"});
    EXPECT_THROW((void)dsd::reports::ReportManager{source / "data"}.export_reports(
                     app, request({ReportType::DuctWeight})),
                 std::invalid_argument);
    EXPECT_TRUE(std::filesystem::is_empty(directory));
}

TEST_F(ExcelReports, MultipleNetworksCanShareOneWorkbookOrUseSeparateWorkbooks) {
    auto second = network();
    second.id = "NET-002";
    second.name = L"Second network";
    app.register_network(second);
    auto selection = request({ReportType::DuctWeight});
    selection.network_ids.push_back("NET-002");
    const auto combined =
        dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
    ASSERT_EQ(combined.files.size(), 1);
    OpenXLSX::XLZipArchive output;
    output.open(combined.files.front().string());
    EXPECT_NO_THROW((void)sheet_path(output, "NET-001 Ducts 1"));
    EXPECT_NO_THROW((void)sheet_path(output, "NET-002 Ducts 1"));
    selection.separate_workbooks = true;
    const auto separate =
        dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
    ASSERT_EQ(separate.files.size(), 2);
    EXPECT_EQ(separate.files[0].filename(), "NET-001_Reports.xlsm");
    EXPECT_EQ(separate.files[1].filename(), "NET-002_Reports.xlsm");
}

TEST_F(ExcelReports, MissingTemplateLeavesNoStagedOrPublishedReports) {
    auto data = directory / "missing-data";
    std::filesystem::create_directory(data);
    EXPECT_THROW((void)dsd::reports::ReportManager{data}.export_reports(
                     app, request({ReportType::DuctWeight})),
                 std::exception);
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(directory),
                            std::filesystem::directory_iterator{}),
              1);
}

TEST_F(ExcelReports, FormatOneRoundsElbowAnglesUpAndAssignsFittingsToTheirUpstreamDuct) {
    using namespace dsd::ductsystem;
    const auto config = model().system->config();
    auto root = std::make_shared<SheetMetalNode>(std::make_unique<RectangularDuct>(
        0, 600, config.pressure_level, config.material, 400, 200, 1000));
    auto last = root;
    int id = 1;
    for (double degrees : {20., 30., 31., 45., 46., 120.}) {
        auto child = std::make_shared<SheetMetalNode>(
            std::make_unique<RectangularElbow>(id++, 600, config.pressure_level, config.material,
                                               degrees * std::numbers::pi / 180, 400, 200));
        last->add_child(child);
        last = child;
    }
    for (auto size : {std::pair{800., 100.}, std::pair{800., 200.}, std::pair{200., 100.}}) {
        auto child = std::make_shared<SheetMetalNode>(
            std::make_unique<RectangularReducer>(id++, 600, config.pressure_level, config.material,
                                                 400, 200, 400, 200, size.first, size.second, 300));
        last->add_child(child);
        last = child;
    }
    last->add_child(std::make_shared<SheetMetalNode>(std::make_unique<RectangularDuct>(
        99, 600, config.pressure_level, config.material, 200, 100, 500)));
    NetworkModel fixture;
    fixture.system = std::make_shared<DuctSystem>("Report test", DuctFittingTree{root}, config);
    fixture.topology.air_terminals.push_back(model().topology.air_terminals.front());
    const auto terminal = fixture.topology.air_terminals.front().block.id;
    fixture.item_components[terminal] = {99};
    const auto data = PressureLossReport1Generator{}.generate(fixture, header());
    ASSERT_EQ(data.sections.size(), 2);
    const auto &counts = data.sections.front().fittings;
    EXPECT_EQ(counts[static_cast<unsigned>(FittingCount::Elbow30)], 2);
    EXPECT_EQ(counts[static_cast<unsigned>(FittingCount::Elbow45)], 2);
    EXPECT_EQ(counts[static_cast<unsigned>(FittingCount::Elbow90)], 2);
    EXPECT_EQ(counts[static_cast<unsigned>(FittingCount::Transition)], 2);
    EXPECT_EQ(counts[static_cast<unsigned>(FittingCount::Contraction)], 1);
    for (auto count : data.sections.back().fittings)
        EXPECT_EQ(count, 0);
}

TEST_F(ExcelReports, ManualNetworkWithoutTerminalsExportsAllFourSheetsWithoutGrilleQuantities) {
    auto value = network();
    value.flow_source = NetworkFlowSource::ManualDuctFlows;
    value.air_terminal_blocks_infos.clear();
    value.air_terminals_blocks_vis_rectangles.clear();
    app.register_network(value);
    const auto result = dsd::reports::ReportManager{source / "data"}.export_reports(
        app, request({ReportType::DuctWeight, ReportType::DuctFittingWeight,
                      ReportType::PressureLoss1, ReportType::PressureLoss2}));
    ASSERT_EQ(result.files.size(), 1);
    OpenXLSX::XLZipArchive output;
    output.open(result.files.front().string());
    EXPECT_NO_THROW((void)sheet_path(output, "NET-001 Ducts 1"));
    EXPECT_NO_THROW((void)sheet_path(output, "NET-001 Fittings 1"));
    pugi::xml_document pressure;
    load(pressure, output.getEntry(sheet_path(output, "NET-001 Pressure 1")));
    EXPECT_DOUBLE_EQ(cell(pressure, "C15").child("v").text().as_double(), 1000);
    EXPECT_EQ(cell(pressure, "F48").child("v").text().as_int(), 0);
    EXPECT_EQ(cell(pressure, "F49").child("v").text().as_int(), 0);
    pugi::xml_document pressure2;
    load(pressure2, output.getEntry(sheet_path(output, "NET-001 Pressure 2")));
    EXPECT_NE(
        std::string(cell(pressure2, "A21").child("is").child("t").text().get()).find("DUCT-002"),
        std::string::npos);
}

DuctNetwork register_multi_level(DsdApplication &app, DuctNetwork value) {
    value.id = network_item_id("NET", app.registered_networks().size() + 1);
    value.name += L" " + std::wstring(value.id.begin(), value.id.end());
    ProjectInformation project;
    for (const auto &level : value.multi_level->levels)
        project.building_levels.push_back(
            {level.level_id, std::wstring(level.level_id.begin(), level.level_id.end()),
             level.floor_elevation_mm, "A0"});
    app.register_project_information(project);
    app.register_network(value);
    return value;
}
TEST_F(ExcelReports, MultiLevelWorkbookContainsAllPhysicalComponentsAndEveryTerminalRoute) {
    const auto value = register_multi_level(app, three_level_network());
    const auto &snapshot = *app.registered_network_record(value.id).model;
    auto selection = request({ReportType::DuctWeight, ReportType::DuctFittingWeight,
                              ReportType::PressureLoss1, ReportType::PressureLoss2});
    selection.network_ids = {value.id};
    const auto result = dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
    ASSERT_EQ(result.files.size(), 1);
    EXPECT_EQ(result.files[0].extension(), ".xlsm");
    OpenXLSX::XLZipArchive output;
    output.open(result.files[0].string());
    const ReportHeader info{{}, value.id, value.name, value.system_type, "2026-12-12"};
    pugi::xml_document ducts, fittings, pressure1, pressure2;
    load(ducts, output.getEntry(sheet_path(output, value.id + " Ducts 1")));
    load(fittings, output.getEntry(sheet_path(output, value.id + " Fittings 1")));
    load(pressure1, output.getEntry(sheet_path(output, value.id + " Pressure 1")));
    load(pressure2, output.getEntry(sheet_path(output, value.id + " Pressure 2")));
    const auto duct_data = DuctWeightReportGenerator{}.generate(snapshot, info);
    for (std::size_t i = 0; i < duct_data.rows.size(); ++i) {
        const auto address = "D" + std::to_string(21 + i);
        EXPECT_DOUBLE_EQ(cell(ducts, address.c_str()).child("v").text().as_double(),
                         duct_data.rows[i].length_m);
    }
    const auto fitting_data = DuctFittingWeightReportGenerator{}.generate(snapshot, info);
    for (std::size_t i = 0; i < fitting_data.rows.size(); ++i) {
        const auto address = "D" + std::to_string(21 + i);
        EXPECT_NEAR(cell(fittings, address.c_str()).child("v").text().as_double(),
                    fitting_data.rows[i].area_m2, 1e-12);
    }
    EXPECT_DOUBLE_EQ(cell(pressure1, "C15").child("v").text().as_double(), 800);
    EXPECT_EQ(cell(pressure1, "F48").child("v").text().as_int(), 1);
    dsd::pressureloss::PressureLossTablesManager tables{source / "data/pressure_loss/config.yaml"};
    const auto loss = app.calculate_network_pressure_loss(value.id, tables);
    const auto data = PressureLossReport2Generator{}.generate(snapshot, loss, info);
    ASSERT_EQ(data.routes.size(), 2);
    std::size_t routes = 0;
    for (auto row : pressure2.document_element().child("sheetData").children("row")) {
        const auto number = std::string(row.attribute("r").value());
        if (std::string(
                cell(pressure2, ("B" + number).c_str()).child("is").child("t").text().get()) !=
            "Route total")
            continue;
        ASSERT_LT(routes, data.routes.size());
        EXPECT_NEAR(cell(pressure2, ("J" + number).c_str()).child("v").text().as_double(),
                    data.routes[routes++].total_loss_pa, 1e-10);
    }
    EXPECT_EQ(routes, data.routes.size());
    EXPECT_FALSE(
        app.registered_network_record(value.id).generation); // Reports need no drawing entities.
    EXPECT_TRUE(output.hasEntry("xl/vbaProject.bin"));
}
TEST_F(ExcelReports, MixedSingleAndMultiLevelSelectionSupportsCombinedAndSeparateWorkbooks) {
    const auto value = register_multi_level(app, two_riser_network());
    auto selection = request({ReportType::DuctWeight});
    selection.network_ids.push_back(value.id);
    const auto combined =
        dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
    ASSERT_EQ(combined.files.size(), 1);
    OpenXLSX::XLZipArchive output;
    output.open(combined.files[0].string());
    EXPECT_NO_THROW(sheet_path(output, "NET-001 Ducts 1"));
    EXPECT_NO_THROW(sheet_path(output, value.id + " Ducts 1"));
    selection.separate_workbooks = true;
    const auto separate =
        dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
    ASSERT_EQ(separate.files.size(), 2);
    EXPECT_EQ(separate.files[1].filename(), value.id + "_Reports.xlsm");
}
TEST_F(ExcelReports, MultiLevelReturnAndExhaustOmitOnlyTheSupplyPressureReport) {
    for (auto type : {NetworkSystemType::Return, NetworkSystemType::Exhaust}) {
        auto network = two_level_network();
        network.system_type = type;
        const auto value = register_multi_level(app, network);
        auto selection = request({ReportType::DuctWeight, ReportType::DuctFittingWeight,
                                  ReportType::PressureLoss1, ReportType::PressureLoss2});
        selection.network_ids = {value.id};
        selection.separate_workbooks = true;
        const auto result =
            dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
        ASSERT_EQ(result.files.size(), 1);
        EXPECT_EQ(result.notes.size(), 1);
        OpenXLSX::XLZipArchive output;
        output.open(result.files[0].string());
        EXPECT_NO_THROW(sheet_path(output, value.id + " Ducts 1"));
        EXPECT_NO_THROW(sheet_path(output, value.id + " Fittings 1"));
        EXPECT_THROW(sheet_path(output, value.id + " Pressure 2"), std::runtime_error);
        pugi::xml_document pressure;
        load(pressure, output.getEntry(sheet_path(output, value.id + " Pressure 1")));
        EXPECT_EQ(cell(pressure, "F48").child("v").text().as_int(), 0);
        EXPECT_EQ(cell(pressure, "F49").child("v").text().as_int(), 1);
    }
}
TEST_F(ExcelReports, MultiLevelManualDimensionOnlyNetworksExportZeroLossesWithoutGrilles) {
    auto network = two_level_network();
    network.air_terminal_blocks_infos.clear();
    for (auto &level : network.multi_level->levels)
        std::erase(level.item_ids, "AT-001");
    for (auto &segment : network.segmented_lines_infos)
        segment.metadata["flow"] = "0";
    for (auto &riser : network.multi_level->risers)
        for (auto &span : riser.spans)
            span.inputs["flow"] = "0";
    const auto value = register_multi_level(app, network);
    auto selection = request({ReportType::DuctWeight, ReportType::DuctFittingWeight,
                              ReportType::PressureLoss1, ReportType::PressureLoss2});
    selection.network_ids = {value.id};
    const auto result = dsd::reports::ReportManager{source / "data"}.export_reports(app, selection);
    ASSERT_EQ(result.files.size(), 1);
    OpenXLSX::XLZipArchive output;
    output.open(result.files[0].string());
    pugi::xml_document pressure;
    load(pressure, output.getEntry(sheet_path(output, value.id + " Pressure 1")));
    EXPECT_EQ(cell(pressure, "F48").child("v").text().as_int(), 0);
    EXPECT_EQ(cell(pressure, "F49").child("v").text().as_int(), 0);
    load(pressure, output.getEntry(sheet_path(output, value.id + " Pressure 2")));
    EXPECT_NE(
        std::string(cell(pressure, "A21").child("is").child("t").text().get()).find("DUCT-002"),
        std::string::npos);
}

TEST_F(ExcelReports, InconsistentMultiLevelNetworkDoesNotPublishPartOfAMixedBatch) {
    const auto value = register_multi_level(app, two_level_network());
    app.update_source_consistency(value.id, {"missing-riser-indicator"});
    auto selection = request({ReportType::DuctWeight, ReportType::PressureLoss2});
    selection.network_ids.push_back(value.id);
    EXPECT_THROW(dsd::reports::ReportManager{source / "data"}.export_reports(app, selection),
                 std::invalid_argument);
    EXPECT_TRUE(std::filesystem::is_empty(directory));
}

} // namespace
