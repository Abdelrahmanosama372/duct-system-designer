#include "application/network_persistence.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/area_calculator.hpp"
#include "geometry/placement_context_manager.hpp"
#include "network_test_helpers.hpp"
#include "sizing/equal_friction.hpp"
#include "sizing/equal_velocity.hpp"
#include <numbers>
#include <tuple>

namespace dsd::application::test {
namespace {
using namespace ductsystem;

DuctNetwork elevated_network(double difference, double turn = 0, double first_length = 4000,
                             double second_length = 4000) {
    const geometry::Point start{100, 200}, junction{100 + first_length, 200};
    const geometry::Point end{junction.x + second_length * std::cos(turn), junction.y + second_length * std::sin(turn)};
    auto n = draft({path("A", {start, junction}), path("B", {junction, end})});
    n.name = L"Elevation generation";
    n.air_terminal_block_names = {L"Terminal"};
    const Metadata base{
        {"flow", "0"}, {"width", "400"}, {"height", "200"}, {"elevation", "5000"}, {"elevation_reference", "COD"}};
    n.segmented_lines_infos = {{"DUCT-001", {start, junction}, base, {{"A", 0}}},
                               {"DUCT-002", {junction, end}, base, {{"B", 0}}}};
    n.segmented_lines_infos[1].metadata["elevation"] = std::to_string(5000 + difference);
    n.network_ids_tree.root_id = "DUCT-001";
    n.network_ids_tree.parents = {{"DUCT-001", {}}, {"DUCT-002", "DUCT-001"}, {"AT-001", "DUCT-002"}};
    n.air_terminal_blocks_infos = {{"AT-001",
                                    block("T", L"Terminal", end),
                                    {{"flow", "0"}, {"width", "none"}, {"height", "none"}, {"elevation", "1000"}}}};
    return n;
}

NetworkGenerationResult generate(const DuctNetwork &network, double ratio = 1.5) {
    return NetworkGeometryGenerator{}.generate(network, {150, 300, ratio});
}

template <class T> std::vector<const T *> components(const NetworkGenerationResult &result) {
    std::vector<const T *> values;
    for (const auto *node : result.system->preorder_traversal())
        if (auto *component = dynamic_cast<const T *>(&node->component()))
            values.push_back(component);
    return values;
}

const RectangularDuct &source_duct(const NetworkGenerationResult &result, int id) {
    for (const auto *duct : components<RectangularDuct>(result))
        if (duct->id == id)
            return *duct;
    throw std::logic_error("Missing source duct");
}

std::vector<const RectangularElbow *> run_elbows(const NetworkGenerationResult &result) {
    auto values = components<RectangularElbow>(result);
    std::erase_if(values, [](const auto *elbow) {
        return elbow->purpose != ElbowPurpose::Run || elbow->orientation == ElbowOrientation::Horizontal;
    });
    return values;
}

class OffsetGenerationTest : public ::testing::TestWithParam<std::tuple<double, double, double, double>> {};

TEST_P(OffsetGenerationTest, ChoosesDescendingAnglesAndCentersActualProjectedGeometry) {
    const auto [rise, degrees, straight, span] = GetParam();
    const auto result = generate(elevated_network(rise));
    const auto elbows = run_elbows(result);
    ASSERT_EQ(elbows.size(), 2);
    EXPECT_NEAR(elbows[0]->angle, degrees * std::numbers::pi / 180, 1e-10);
    EXPECT_EQ(elbows[0]->orientation, ElbowOrientation::Upward);
    EXPECT_EQ(elbows[1]->orientation, ElbowOrientation::Downward);
    ASSERT_TRUE(elbows[0]->elevation);
    EXPECT_DOUBLE_EQ(elbows[0]->elevation->inlet_cod_mm, 5000);
    EXPECT_NEAR(elbows[1]->elevation->outlet_cod_mm, 5000 + rise, 1e-8);
    const auto &first = result.geometry.at(elbows[0]->id).layout_skeleton.at(0);
    const auto &second = result.geometry.at(elbows[1]->id).layout_skeleton.at(0);
    expect_xy(first.start, 4100 - span / 2, 200);
    expect_xy(second.end, 4100 + span / 2, 200);
    EXPECT_NEAR(*source_duct(result, 0).length, 4000 - span / 2, 1e-7);
    EXPECT_NEAR(*source_duct(result, 1).length, 4000 - span / 2 - 400, 1e-7);
    const auto &upstream = result.geometry.at(0).layout_skeleton.at(0);
    const auto &downstream = result.geometry.at(1).layout_skeleton.at(0);
    expect_xy(upstream.end, first.start.x, first.start.y);
    expect_xy(downstream.start, second.end.x, second.end.y);
    const RectangularDuct *connector = nullptr;
    for (const auto *value : components<RectangularDuct>(result))
        if (!value->ref_line_id && value->plan_visible)
            connector = value;
    ASSERT_NE(connector, nullptr);
    EXPECT_NEAR(*connector->length, straight, 1e-7);
    EXPECT_NEAR(connector->elevation->inlet_cod_mm, elbows[0]->elevation->outlet_cod_mm, 1e-8);
    EXPECT_NEAR(connector->elevation->outlet_cod_mm, elbows[1]->elevation->inlet_cod_mm, 1e-8);
    const auto &projection = result.geometry.at(connector->id);
    ASSERT_EQ(projection.primitives.size(), 4);
    if (degrees == 90) {
        EXPECT_TRUE(projection.layout_skeleton.empty());
    } else {
        EXPECT_NEAR(projection.layout_skeleton.at(0).length(), straight * std::cos(degrees * std::numbers::pi / 180),
                    1e-7);
    }
    auto copy = *connector;
    AreaCalculatorVisitor area(result.system->config().fittings);
    copy.accept(area);
    EXPECT_NEAR(area.area_m2(), 0.0012 * straight, 1e-9);
    for (const auto &[id, geometry] : result.geometry) {
        (void)id;
        for (const auto &primitive : geometry.primitives)
            std::visit(
                [](const auto &edge) {
                    EXPECT_EQ(edge.start.z, 0);
                    if constexpr (std::is_same_v<std::decay_t<decltype(edge)>, dsd::geometry::Line>) {
                        EXPECT_EQ(edge.end.z, 0);
                    } else {
                        EXPECT_EQ(edge.center.z, 0);
                    }
                },
                primitive);
    }
}

INSTANTIATE_TEST_SUITE_P(SupportedAngles, OffsetGenerationTest,
                         ::testing::Values(std::tuple{2000., 90., 1200., 800.},
                                           std::tuple{800., 45., 800., 1131.370849898476},
                                           std::tuple{400., 30., 585.6406460551018, 907.179676972449}));

TEST(ElevationGeneration, DescentsReverseTheVerticalElbowOrientations) {
    const auto result = generate(elevated_network(-800));
    const auto elbows = run_elbows(result);
    ASSERT_EQ(elbows.size(), 2);
    EXPECT_EQ(elbows[0]->orientation, ElbowOrientation::Downward);
    EXPECT_EQ(elbows[1]->orientation, ElbowOrientation::Upward);
    EXPECT_NEAR(elbows[1]->elevation->outlet_cod_mm, 4200, 1e-8);
}

TEST(ElevationGeneration, RotatesTheWholeOffsetInXYAndIgnoresSourceZ) {
    auto n = elevated_network(800);
    const geometry::Transform2D transform{{1500, -300}, 3 * std::numbers::pi / 4};
    for (auto &source : n.lines)
        for (auto &point : source.vertices) {
            point = transform.apply(point);
            point.z = 9000;
        }
    n.root = n.lines[0];
    for (auto &segment : n.segmented_lines_infos) {
        segment.raw_line = segment.raw_line.transformed(transform);
        segment.raw_line.start.z = -9999;
        segment.raw_line.end.z = 9999;
    }
    n.air_terminal_blocks_infos[0].raw_block.insertion =
        transform.apply(n.air_terminal_blocks_infos[0].raw_block.insertion);
    const auto result = generate(n);
    const auto elbows = run_elbows(result);
    ASSERT_EQ(elbows.size(), 2);
    const auto expected = transform.apply({4100 - 565.685424949238, 200});
    expect_xy(result.geometry.at(elbows[0]->id).layout_skeleton.at(0).start, expected.x, expected.y);
    EXPECT_DOUBLE_EQ(source_duct(result, 0).elevation->inlet_cod_mm, 5000);
}

TEST(ElevationGeneration, PreservesTheHorizontalElbowThenPlacesTheOffsetDownstream) {
    const auto result = generate(elevated_network(2000, std::numbers::pi / 2));
    const auto elbows = run_elbows(result);
    ASSERT_EQ(elbows.size(), 2);
    const auto &first = result.geometry.at(elbows[0]->id).layout_skeleton.at(0);
    // Horizontal elbow centerline radius is (1.5+0.5)*400 = 800.
    expect_xy(first.start, 4100, 1000);
    expect_xy(result.geometry.at(1).layout_skeleton.at(0).start, 4100, 1800);
    EXPECT_DOUBLE_EQ(*source_duct(result, 0).length, 3200);
}

TEST(ElevationGeneration, KeepsTheBranchShoeAndPlacesTheOffsetAfterItsOutlet) {
    auto n = elevated_network(0);
    const auto base = n.segmented_lines_infos[0].metadata;
    n.segmented_lines_infos.push_back({"DUCT-003", {{4100, 200}, {4100, 4200}}, base, {{"C", 0}}});
    n.segmented_lines_infos[2].metadata["elevation"] = "7000";
    n.lines.push_back(path("C", {{4100, 200}, {4100, 4200}}));
    n.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("T2", L"Terminal", {4100, 4200}),
         {{"flow", "0"}, {"elevation", "1000"}, {"width", "none"}, {"height", "none"}}});
    const auto result = generate(n);
    const auto elbows = run_elbows(result);
    ASSERT_EQ(elbows.size(), 2);
    // Branch starts at main half-width 200 + shoe length 150.
    expect_xy(result.geometry.at(elbows[0]->id).layout_skeleton.at(0).start, 4100, 550);
    EXPECT_NEAR(*source_duct(result, 2).length, 2450, 1e-7);
}

TEST(ElevationGeneration, RejectsActualSpaceShortagesIncludingTwoOffsetsSharingOneDuct) {
    EXPECT_THROW((void)generate(elevated_network(200)), geometry::PlacementError);
    EXPECT_THROW((void)generate(elevated_network(800, 0, 400, 4000)), geometry::PlacementError);
    auto n = elevated_network(2000, 0, 700, 700);
    const auto start = n.segmented_lines_infos[1].raw_line.end;
    const geometry::Point end{start.x + 700, start.y};
    auto values = n.segmented_lines_infos[1].metadata;
    values["elevation"] = "9000";
    n.segmented_lines_infos.push_back({"DUCT-003", {start, end}, values, {{"C", 0}}});
    n.lines.push_back(path("C", {start, end}));
    n.air_terminal_blocks_infos[0].raw_block = block("T", L"Terminal", end);
    n.air_terminal_blocks_infos[0].metadata["width"] = "400";
    n.air_terminal_blocks_infos[0].metadata["height"] = "200";
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    EXPECT_THROW((void)generate(n), geometry::PlacementError);
}

TEST(ElevationGeneration, RejectsSizeOrFlowChangesAcrossElevationTransitions) {
    auto n = elevated_network(2000);
    n.segmented_lines_infos[1].metadata["width"] = "350";
    EXPECT_THROW((void)generate(n), geometry::PlacementError);
    n = elevated_network(2000);
    n.segmented_lines_infos[0].metadata["flow"] = "100";
    n.segmented_lines_infos[1].metadata["flow"] = "200";
    EXPECT_THROW((void)generate(n), geometry::PlacementError);
}

TEST(ElevationGeneration, FailedRegenerationWithTheSelectedRadiusPreservesPublishedGeometry) {
    auto n = elevated_network(450);
    for (auto &segment : n.segmented_lines_infos)
        segment.metadata["height"] = "400";
    n.air_terminal_blocks_infos[0].metadata["width"] = "400";
    n.air_terminal_blocks_infos[0].metadata["height"] = "400";
    DsdApplication app;
    ASSERT_TRUE(app.analyze_network(n).ok());
    app.register_network(n);
    app.commit_network_generation(app.prepare_network_generation(n.id, {150, 300, 1}));
    const auto previous = app.registered_network_record(n.id).generation->system;
    EXPECT_THROW((void)app.prepare_network_generation(n.id, {150, 300, 2}), geometry::PlacementError);
    EXPECT_EQ(app.registered_network_record(n.id).generation->system, previous);
}

TEST(TerminalConnectionGeneration, EndDropIncludesHiddenVerticalDuctAndReducerEndingAtTheNeck) {
    auto n = elevated_network(0);
    n.air_terminal_blocks_infos[0].metadata["width"] = "200";
    n.air_terminal_blocks_infos[0].metadata["height"] = "150";
    const auto result = generate(n);
    const RectangularDuct *vertical = nullptr;
    for (const auto *duct : components<RectangularDuct>(result))
        if (!duct->plan_visible)
            vertical = duct;
    ASSERT_NE(vertical, nullptr);
    EXPECT_DOUBLE_EQ(vertical->elevation->inlet_cod_mm, 4600);
    EXPECT_DOUBLE_EQ(vertical->elevation->outlet_cod_mm, 1300);
    EXPECT_DOUBLE_EQ(*vertical->length, 3300);
    const auto reducers = components<RectangularReducer>(result);
    ASSERT_EQ(reducers.size(), 1);
    EXPECT_FALSE(reducers[0]->plan_visible);
    EXPECT_DOUBLE_EQ(reducers[0]->elevation->outlet_cod_mm, 1000);
    EXPECT_EQ(reducers[0]->outlet_width, 200);
    EXPECT_EQ(reducers[0]->outlet_height, 150);
    for (const auto *node : result.system->preorder_traversal()) {
        const auto &rectangle = dynamic_cast<const RectangularSheetMetalComponent &>(node->component());
        if (!rectangle.plan_visible) {
            EXPECT_TRUE(result.geometry.at(rectangle.id).primitives.empty());
            EXPECT_TRUE(result.geometry.at(rectangle.id).layout_skeleton.empty());
        }
    }
    AnnotationSettings settings{true, true, true, 150, 100, AnnotationPlacement::Above, L"Notes", L"Standard"};
    const auto annotations = DuctAnnotationFactory{}.create(result, settings);
    ASSERT_EQ(annotations.annotations.size(), 2);
    EXPECT_EQ(annotations.annotations[0].lines.back(), "BOD 4900");
}

TEST(TerminalConnectionGeneration, InlineTakeoffAndItsWholeVerticalConnectionStayOutOfPlanGeometry) {
    auto n = elevated_network(0);
    n.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("INLINE", L"Terminal", {4100, 200}),
         {{"flow", "250"}, {"elevation", "1500"}, {"width", "200"}, {"height", "100"}}});
    const auto result = generate(n);
    const auto shoes = components<RectangularShoeTakeoff>(result);
    ASSERT_EQ(shoes.size(), 1);
    EXPECT_EQ(shoes[0]->orientation, TakeoffOrientation::Downward);
    EXPECT_FALSE(shoes[0]->plan_visible);
    EXPECT_EQ(result.item_components.at("AT-002").size(), 4);
    const auto ids = result.item_components.at("AT-002");
    for (const auto *node : result.system->preorder_traversal()) {
        const auto &c = dynamic_cast<const RectangularSheetMetalComponent &>(node->component());
        if (c.id != 0 && std::find(ids.begin(), ids.end(), c.id) != ids.end()) {
            EXPECT_FALSE(c.plan_visible);
        }
    }
}

TEST(TerminalConnectionGeneration, InlineBranchUsesOwnFlowAndNetworkSizingWithoutMainOrNeckWidth) {
    for (auto method : {NetworkSizingMethod::EqualFriction, NetworkSizingMethod::EqualVelocity}) {
        for (int neck : {200, 600}) {
            SCOPED_TRACE(neck);
            auto n = elevated_network(0);
            n.sizing.method = method;
            n.sizing.minimum_mm = 150;
            n.sizing.maximum_mm = 1000;
            n.sizing.increment_mm = 50;
            n.sizing.aspect_ratio = 1.5;
            n.sizing.velocity_fpm = 900;
            for (auto &segment : n.segmented_lines_infos) {
                segment.metadata["width"] = "1000";
                segment.metadata["height"] = "500";
            }
            n.air_terminal_blocks_infos.push_back({"AT-002",
                                                   block("INLINE", L"Terminal", {4100, 200}),
                                                   {{"flow", "500"},
                                                    {"elevation", "1500"},
                                                    {"width", std::to_string(neck)},
                                                    {"height", std::to_string(neck)}}});
            const auto config = n.sizing.to_sizer_config();
            const auto expected = method == NetworkSizingMethod::EqualFriction
                                      ? sizing::EqualFrictionDuctSizer{config}.size_duct(sizing::SizingContext{500})
                                      : sizing::EqualVelocityDuctSizer{config}.size_duct(sizing::SizingContext{500});
            const auto result = generate(n);
            const auto shoes = components<RectangularShoeTakeoff>(result);
            ASSERT_EQ(shoes.size(), 1);
            EXPECT_EQ(shoes[0]->width, expected.width);
            EXPECT_EQ(shoes[0]->height, expected.height);
            EXPECT_NE(shoes[0]->width, 1000);
            EXPECT_DOUBLE_EQ(shoes[0]->flow, 500);
            const SheetMetalNode *takeoff = nullptr;
            for (const auto *entry : result.system->preorder_traversal())
                if (entry->component().id == shoes[0]->id)
                    takeoff = entry;
            ASSERT_NE(takeoff, nullptr);
            ASSERT_EQ(takeoff->children().size(), 1);
            const auto &drop = dynamic_cast<const RectangularDuct &>(takeoff->children()[0]->component());
            EXPECT_EQ(drop.width, expected.width);
            EXPECT_EQ(drop.height, expected.height);
            EXPECT_DOUBLE_EQ(drop.flow, 500);
            EXPECT_DOUBLE_EQ(*drop.length, 2800);
            EXPECT_DOUBLE_EQ(drop.elevation->inlet_cod_mm, 4600);
            EXPECT_DOUBLE_EQ(drop.elevation->outlet_cod_mm, 1800);
            ASSERT_EQ(takeoff->children()[0]->children().size(), 1);
            const auto &reducer =
                dynamic_cast<const RectangularReducer &>(takeoff->children()[0]->children()[0]->component());
            EXPECT_EQ(reducer.inlet_width, expected.width);
            EXPECT_EQ(reducer.inlet_height, expected.height);
            EXPECT_EQ(reducer.outlet_width, neck);
            EXPECT_EQ(reducer.outlet_height, neck);
            EXPECT_FALSE(shoes[0]->plan_visible);
            EXPECT_FALSE(drop.plan_visible);
            EXPECT_FALSE(reducer.plan_visible);
        }
    }
}

TEST(TerminalConnectionGeneration, InlineBranchOmitsReducerWhenSizedSectionMatchesAlignedNeck) {
    auto n = elevated_network(0);
    const auto expected =
        sizing::EqualFrictionDuctSizer{n.sizing.to_sizer_config()}.size_duct(sizing::SizingContext{500});
    auto terminal = block("INLINE", L"Terminal", {4100, 200});
    terminal.rotation = std::numbers::pi / 2;
    n.air_terminal_blocks_infos.push_back({"AT-002",
                                           terminal,
                                           {{"flow", "500"},
                                            {"elevation", "1500"},
                                            {"width", std::to_string(expected.width)},
                                            {"height", std::to_string(expected.height)}}});
    const auto result = generate(n);
    EXPECT_TRUE(components<RectangularReducer>(result).empty());
    const auto shoes = components<RectangularShoeTakeoff>(result);
    ASSERT_EQ(shoes.size(), 1);
    for (const auto *entry : result.system->preorder_traversal()) {
        if (entry->component().id != shoes[0]->id)
            continue;
        ASSERT_EQ(entry->children().size(), 1);
        EXPECT_TRUE(entry->children()[0]->children().empty());
        const auto &drop = dynamic_cast<const RectangularDuct &>(entry->children()[0]->component());
        EXPECT_DOUBLE_EQ(*drop.length, 3250);
    }
}

TEST(TerminalConnectionGeneration, InlineBranchRequiresPositiveTerminalFlow) {
    for (const auto *flow : {"0", "-1", "nan", "invalid"}) {
        auto n = elevated_network(0);
        n.air_terminal_blocks_infos.push_back(
            {"AT-002",
             block("INLINE", L"Terminal", {4100, 200}),
             {{"flow", flow}, {"elevation", "1500"}, {"width", "200"}, {"height", "200"}}});
        try {
            (void)generate(n);
            FAIL() << "Inline branches must not inherit main dimensions when flow is invalid";
        } catch (const geometry::PlacementError &error) {
            EXPECT_NE(std::string(error.what()).find("AT-002: positive terminal flow"), std::string::npos);
        }
    }
}

TEST(TerminalConnectionGeneration, MissingNeckDimensionsInheritTheSupplyingDuctButInsufficientHeightFails) {
    auto n = elevated_network(0);
    const auto result = generate(n);
    EXPECT_TRUE(components<RectangularReducer>(result).empty());
    n.air_terminal_blocks_infos[0].metadata["elevation"] = "4300";
    EXPECT_THROW((void)generate(n), geometry::PlacementError);
    n.air_terminal_blocks_infos[0].metadata["elevation"] = "4000";
    n.air_terminal_blocks_infos[0].metadata["width"] = "200";
    n.air_terminal_blocks_infos[0].metadata["height"] = "100";
    ASSERT_TRUE(NetworkAnalyzer{}.analyze(n).ok());
    EXPECT_THROW((void)generate(n), geometry::PlacementError);
}

TEST(ElevationPersistence, RetainsProfilesPitchHiddenComponentsAndTerminalReducersInTheCurrentFormat) {
    auto n = elevated_network(800);
    n.air_terminal_blocks_infos[0].metadata["width"] = "200";
    n.air_terminal_blocks_infos[0].metadata["height"] = "100";
    persistence::NetworkRecord record;
    record.registered.network = n;
    record.registered.generation = generate(n);
    const auto encoded = persistence::NetworkRecordCodec::encode_network(record);
    const auto restored = persistence::NetworkRecordCodec::decode_network(encoded);
    EXPECT_EQ(persistence::NetworkRecordCodec::encode_network(restored), encoded);
    const auto before = record.registered.generation->system->preorder_traversal();
    const auto after = restored.registered.generation->system->preorder_traversal();
    ASSERT_EQ(after.size(), before.size());
    for (std::size_t i = 0; i < before.size(); ++i) {
        const auto &a = dynamic_cast<const RectangularSheetMetalComponent &>(before[i]->component());
        const auto &b = dynamic_cast<const RectangularSheetMetalComponent &>(after[i]->component());
        ASSERT_TRUE(b.elevation);
        EXPECT_EQ(b.plan_visible, a.plan_visible);
        EXPECT_DOUBLE_EQ(b.elevation->inlet_cod_mm, a.elevation->inlet_cod_mm);
        EXPECT_DOUBLE_EQ(b.elevation->outlet_pitch, a.elevation->outlet_pitch);
    }
    EXPECT_EQ(restored.registered.generation->topology.ducts[1].cod_elevation, 5800);
}

TEST(ElevationPersistence, PreservesTheHiddenInlineTakeoffOrientationAndOwnership) {
    auto n = elevated_network(0);
    n.air_terminal_blocks_infos.push_back(
        {"AT-002",
         block("INLINE", L"Terminal", {4100, 200}),
         {{"flow", "250"}, {"elevation", "1500"}, {"width", "200"}, {"height", "100"}}});
    persistence::NetworkRecord record;
    record.registered.network = n;
    record.registered.generation = generate(n);
    const auto bytes = persistence::NetworkRecordCodec::encode_network(record);
    const auto restored = persistence::NetworkRecordCodec::decode_network(bytes);
    EXPECT_EQ(persistence::NetworkRecordCodec::encode_network(restored), bytes);
    const auto shoes = components<RectangularShoeTakeoff>(*restored.registered.generation);
    ASSERT_EQ(shoes.size(), 1);
    EXPECT_EQ(shoes[0]->orientation, TakeoffOrientation::Downward);
    EXPECT_FALSE(shoes[0]->plan_visible);
    EXPECT_EQ(restored.registered.generation->item_components.at("AT-002"),
              record.registered.generation->item_components.at("AT-002"));
}
} // namespace
} // namespace dsd::application::test
