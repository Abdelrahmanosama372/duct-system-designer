#include "application/application.hpp"
#include "application/multi_level_network.hpp"
#include "application/network_persistence.hpp"
#include "network_test_helpers.hpp"
#include "application/multi_level_drawing.hpp"
#include <functional>
#include <gtest/gtest.h>

namespace dsd::application::test {
namespace {
std::vector<BuildingLevel> project_levels() {
    return {{"LVL-0", L"Ground", 0, "A0"},
            {"LVL-1", L"First", 3000, "A1"},
            {"LVL-2", L"Second", 6000, "A2"}};
}
MultiLevelDefinition definition() {
    return {{{"LVL-0", {"DUCT-001", "AT-001"}, {L"Terminal"}, {}},
             {"LVL-1", {"DUCT-002"}, {}, {}},
             {"LVL-2", {"DUCT-003"}, {}, {}}},
            {{"R-01",
              {{"C-002", "LVL-2", "B2", {}},
               {"C-000", "LVL-0", "B0", {}},
               {"C-001", "LVL-1", "B1", {}}},
              {{"DUCT-004", "C-002", "C-001"}, {"DUCT-005", "C-001", "C-000"}}}}};
}
TEST(MultiLevelDefinitionTest, RefreshesSnapshotsOnlyOnExplicitCapture) {
    auto value = definition();
    auto levels = project_levels();
    capture_level_snapshots(value, levels);
    EXPECT_EQ(value.levels[1].boundary_handle, "A1");
    EXPECT_DOUBLE_EQ(value.levels[1].floor_elevation_mm, 3000);
    levels[1].elevation_mm = 3500;
    levels[1].boundary_handle = "FF";
    validate_multi_level_definition(value, levels);
    EXPECT_DOUBLE_EQ(value.levels[1].floor_elevation_mm, 3000);
    EXPECT_EQ(value.levels[1].boundary_handle, "A1");
    capture_level_snapshots(value, levels);
    EXPECT_DOUBLE_EQ(value.levels[1].floor_elevation_mm, 3500);
    EXPECT_EQ(value.levels[1].boundary_handle, "FF");
}
TEST(MultiLevelDefinitionTest, AcceptsConnectionsPickedOutOfElevationOrderAndIndependentRisers) {
    auto value = definition();
    auto second = value.risers.front();
    second.id = "R-02";
    for (auto& connection : second.connections) {
        connection.id = "OTHER-" + connection.id;
        connection.source_handle = "C" + connection.source_handle;
    }
    for (auto& span : second.spans) {
        span.id = "OTHER-" + span.id;
        span.upper_connection_id = "OTHER-" + span.upper_connection_id;
        span.lower_connection_id = "OTHER-" + span.lower_connection_id;
    }
    value.risers.push_back(second);
    EXPECT_NO_THROW(validate_multi_level_definition(value, project_levels()));
}
TEST(MultiLevelDrawingTest, RotatedRectangleUsesOnlyXYAndRejectsSkewedAndCurvedIndicators) {
    SourcePath path{"A",L"Ducts",{{0,100,99},{100,0,99},{200,100,99},{100,200,99}},true};
    const auto corners=connection_rectangle(path);
    EXPECT_EQ(rectangle_center(corners).x,100);
    EXPECT_EQ(corners[0].z,0);
    LevelBoundary level{{"LVL-0",L"Ground",0,"A"},corners};
    EXPECT_TRUE(contains_xy(level,{100,100},5));
    EXPECT_FALSE(contains_xy(level,{300,100},5));
    path.vertices[1].x=110;
    EXPECT_THROW(connection_rectangle(path),std::invalid_argument);
    path.has_curves=true;
    EXPECT_THROW(connection_rectangle(path),std::invalid_argument);
}
TEST(MultiLevelDrawingTest, AttachmentRequiresOneEndpointAtAnEdgeMidpointAndIgnoresCrossStrokes) {
    RiserConnection connection{"C-001","LVL-0","A",{{{0,0},{200,0},{200,200},{0,200}}}};
    EXPECT_TRUE(is_indicator_stroke({"B",L"Ducts",{{0,0},{200,200}}},connection,5));
    EXPECT_TRUE(is_indicator_stroke({"B",L"Ducts",{{0,0},{100,100},{200,200}}},connection,5));
    EXPECT_FALSE(is_indicator_stroke({"D",L"Ducts",{{100,0},{100,-500}}},connection,5));
    std::vector<LineInfo> segments{{"DUCT-001",{{100,-500},{100,3}},{},{}}};
    EXPECT_EQ(connection_attachment(connection,segments,5).first,"DUCT-001");
    segments.push_back({"DUCT-002",{{100,200},{100,700}},{},{}});
    EXPECT_THROW(connection_attachment(connection,segments,5),std::invalid_argument);
    segments.clear();
    EXPECT_THROW(connection_attachment(connection,segments,5),std::invalid_argument);
}
struct InvalidDefinition {
    const char* name;
    std::function<void(MultiLevelDefinition&, std::vector<BuildingLevel>&)> change;
};
class MultiLevelDefinitionValidation : public ::testing::TestWithParam<InvalidDefinition> {};
TEST_P(MultiLevelDefinitionValidation, RejectsInvalidOwnershipOrReferences) {
    auto value = definition();
    auto levels = project_levels();
    GetParam().change(value, levels);
    EXPECT_THROW(validate_multi_level_definition(value, levels), std::invalid_argument);
}
INSTANTIATE_TEST_SUITE_P(
    StructuralRules, MultiLevelDefinitionValidation,
    ::testing::Values(
        InvalidDefinition{"NoLevels", [](auto& d, auto&) { d.levels.clear(); }},
        InvalidDefinition{"NoRisers", [](auto& d, auto&) { d.risers.clear(); }},
        InvalidDefinition{"UnknownProjectLevel",
                          [](auto& d, auto&) { d.levels[0].level_id = "LVL-99"; }},
        InvalidDefinition{"MissingBoundary", [](auto&, auto& l) { l[0].boundary_handle.clear(); }},
        InvalidDefinition{"RepeatedLevel", [](auto& d, auto&) { d.levels.push_back(d.levels[0]); }},
        InvalidDefinition{"ItemInTwoLevels",
                          [](auto& d, auto&) { d.levels[1].item_ids.push_back("DUCT-001"); }},
        InvalidDefinition{"RepeatedRiserID",
                          [](auto& d, auto&) { d.risers.push_back(d.risers[0]); }},
        InvalidDefinition{"ConnectionWithoutLevel",
                          [](auto& d, auto&) { d.risers[0].connections[0].level_id.clear(); }},
        InvalidDefinition{"TwoConnectionsOnOneLevel",
                          [](auto& d, auto&) { d.risers[0].connections[0].level_id = "LVL-0"; }},
        InvalidDefinition{"RepeatedConnectionID",
                          [](auto& d, auto&) { d.risers[0].connections[0].id = "C-000"; }},
        InvalidDefinition{"ReusedIndicator",
                          [](auto& d, auto&) { d.risers[0].connections[0].source_handle = "B0"; }},
        InvalidDefinition{"MissingSpan", [](auto& d, auto&) { d.risers[0].spans.pop_back(); }},
        InvalidDefinition{
            "UnknownConnection",
            [](auto& d, auto&) { d.risers[0].spans[0].upper_connection_id = "C-999"; }},
        InvalidDefinition{"UpwardSpan",
                          [](auto& d, auto&) {
                              std::swap(d.risers[0].spans[0].upper_connection_id,
                                        d.risers[0].spans[0].lower_connection_id);
                          }},
        InvalidDefinition{
            "SkippedConnection",
            [](auto& d, auto&) { d.risers[0].spans[0].lower_connection_id = "C-000"; }},
        InvalidDefinition{"RepeatedSpanPair",
                          [](auto& d, auto&) {
                              auto& s = d.risers[0].spans;
                              s[1].upper_connection_id = s[0].upper_connection_id;
                              s[1].lower_connection_id = s[0].lower_connection_id;
                          }},
        InvalidDefinition{"SpanIDMatchesPlanItem",
                          [](auto& d, auto&) { d.risers[0].spans[0].id = "DUCT-001"; }},
        InvalidDefinition{"EqualLevelElevations",
                          [](auto&, auto& l) { l[0].elevation_mm = l[1].elevation_mm; }}),
    [](const auto& info) { return info.param.name; });
TEST(MultiLevelDefinitionTest, RequiresSavedLevelsAndBoundariesAndDefersPersistence) {
    DsdApplication app;
    auto network = app.prepare_network(draft({path("A", {{0, 0}, {2000, 0}})}), {});
    network.name = L"Multi-level";
    supply_registration_inputs(network);
    network.segmented_lines_infos.front().metadata["flow"] = "100";
    ASSERT_TRUE(app.analyze_network(network).ok());
    network.multi_level = definition();
    EXPECT_THROW((void)app.prepare_network(network, {}), std::invalid_argument);
    EXPECT_THROW(app.register_network(network), std::invalid_argument);
    EXPECT_TRUE(app.registered_networks().empty());
    persistence::NetworkRecord record;
    record.registered.network = network;
    EXPECT_THROW((void)persistence::NetworkRecordCodec::encode_network(record),
                 std::invalid_argument);
}
} // namespace
} // namespace dsd::application::test
