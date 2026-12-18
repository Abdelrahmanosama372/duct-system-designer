#include "application/network_topology_analyzer.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "geometry/placement_context_manager.hpp"
#include "network_test_helpers.hpp"
#include "sizing/equal_velocity.hpp"
#include <cmath>
#include <numbers>
#include <tuple>

namespace dsd::application::test {
namespace {
using namespace ductsystem;

class NetworkGenerationTest : public ::testing::Test {
protected:
    DsdApplication application;
    FittingSizingConfig fittings{150, 300, 1.5};

    DuctNetwork network(std::vector<SourcePath> paths) {
        auto value = draft(std::move(paths));
        value.name = L"Supply";
        // Model registered segments explicitly: equipment/property boundaries can
        // preserve collinear pieces that discovery would otherwise merge.
        for (const auto &source : value.lines)
            for (std::size_t i = 1; i < source.vertices.size(); ++i) {
                const auto id = network_item_id("DUCT", value.segmented_lines_infos.size() + 1);
                value.segmented_lines_infos.push_back({id,
                                                       {source.vertices[i - 1], source.vertices[i]},
                                                       {{"flow", "1000"}, {"width", "400"}, {"height", "200"}},
                                                       {{source.source_id, i - 1}}});
                value.network_ids_tree.parents[id] = std::nullopt;
            }
        value.network_ids_tree.root_id = value.segmented_lines_infos.front().id;
        return value;
    }

    NetworkGenerationResult generate(DuctNetwork value) {
        restore_network_fixture(application, std::move(value));
        return application.prepare_network_generation("NET-001", fittings);
    }

    template <class T> std::vector<const T *> components(const NetworkGenerationResult &result) {
        std::vector<const T *> values;
        for (const auto *node : result.system->preorder_traversal())
            if (const auto *c = dynamic_cast<const T *>(&node->component()))
                if (c->plan_visible)
                    values.push_back(c);
        return values;
    }
};

TEST_F(NetworkGenerationTest, RegistersOpposingBranchesWithEndpointOffsetsWithinConnectionTolerance) {
    auto value = network({path("main", {{0, 0}, {4000, 0}}), path("left", {{4002, 1}, {4002, 4000}}),
                          path("right", {{3998, -1}, {3998, -4000}})});
    supply_registration_inputs(value);
    ASSERT_NO_THROW(application.register_network(value));
    const auto result = application.prepare_network_generation(value.id, fittings);
    EXPECT_EQ(components<RectangularShoeTakeoff>(result).size(), 2);
    EXPECT_EQ(components<RectangularEndcap>(result).size(), 1);
}

TEST_F(NetworkGenerationTest, RegistersStraightContinuationWithSmallEndpointOffsetsAtATee) {
    auto value = network({path("main", {{0, 0}, {4000, 0}}), path("straight", {{4001, 1}, {8000, 1}}),
                          path("branch", {{3999, -1}, {3999, 4000}})});
    supply_registration_inputs(value);
    ASSERT_NO_THROW(application.register_network(value));
    const auto result = application.prepare_network_generation(value.id, fittings);
    EXPECT_EQ(components<RectangularShoeTakeoff>(result).size(), 1);
    EXPECT_TRUE(components<RectangularEndcap>(result).empty());
}

TEST_F(NetworkGenerationTest, RejectsGenuinelyObliqueBranchesAndReportsTheirIdsAndAngle) {
    const auto value = network({path("main", {{0, 0}, {4000, 0}}), path("oblique", {{4000, 0}, {7000, 3000}}),
                                path("right", {{4000, 0}, {4000, -4000}})});
    try {
        (void)generate(value);
        FAIL() << "A 45-degree branch must not be modelled as a perpendicular takeoff";
    } catch (const std::invalid_argument &error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("DUCT-001 -> DUCT-002"), std::string::npos);
        EXPECT_NE(message.find("45.000000"), std::string::npos);
    }
}

TEST_F(NetworkGenerationTest, SizesAutomaticRootFromSavedVelocityAndKeepsInputAutomatic) {
    auto value = network({path("a", {{0, 0, 300}, {4000, 0, -900}})});
    value.sizing.method = NetworkSizingMethod::EqualVelocity;
    value.sizing.velocity_fpm = 800;
    value.segmented_lines_infos[0].metadata = {{"flow", "1000"}, {"width", "AC"}, {"height", "AC"}};
    const auto expected =
        sizing::EqualVelocityDuctSizer{value.sizing.to_sizer_config()}.size_duct(sizing::SizingContext{1000});
    const auto result = generate(value);
    const auto ducts = components<RectangularDuct>(result);
    ASSERT_EQ(ducts.size(), 1);
    EXPECT_EQ(ducts[0]->width, expected.width);
    EXPECT_EQ(ducts[0]->height, expected.height);
    EXPECT_EQ(application.registered_network(value.id).segmented_lines_infos[0].metadata.at("width"), "AC");
    EXPECT_FALSE(application.registered_network_record(value.id).generation);
    for (const auto &edge : result.geometry.at(0).primitives) {
        EXPECT_EQ(std::get<geometry::Line>(edge).start.z, 0);
        EXPECT_EQ(std::get<geometry::Line>(edge).end.z, 0);
    }
}

TEST_F(NetworkGenerationTest, PartialDimensionsAreSizedWithoutKeepingTheEnteredSide) {
    auto value = network({path("a", {{0, 0}, {4000, 0}})});
    value.segmented_lines_infos[0].metadata["height"] = "AC";
    value.segmented_lines_infos[0].metadata["width"] = "1777";
    const auto result = generate(value);
    EXPECT_NE(components<RectangularDuct>(result)[0]->width, 1777);
}

TEST_F(NetworkGenerationTest, PreservesExplicitDimensionsWithoutRequiringFlow) {
    auto value = network({path("a", {{0, 0}, {4000, 0}})});
    value.segmented_lines_infos[0].metadata["flow"] = "0";
    const auto result = generate(value);
    const auto *duct = components<RectangularDuct>(result)[0];
    EXPECT_EQ(duct->width, 400);
    EXPECT_EQ(duct->height, 200);
    EXPECT_DOUBLE_EQ(*duct->length, 4000);
}

TEST_F(NetworkGenerationTest, InsertsReducerAtFixedOffsetAndTrimsAdjacentDucts) {
    auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {7000, 0}})});
    ASSERT_EQ(value.segmented_lines_infos.size(), 2);
    value.segmented_lines_infos[1].metadata["width"] = "300";
    value.segmented_lines_infos[1].metadata["height"] = "150";
    const auto result = generate(value);
    const auto reducers = components<RectangularReducer>(result);
    ASSERT_EQ(reducers.size(), 1);
    EXPECT_EQ(reducers[0]->inlet_width, 400);
    EXPECT_EQ(reducers[0]->outlet_width, 300);
    EXPECT_EQ(reducers[0]->length, 300);
    const auto &skeleton = result.geometry.at(reducers[0]->id).layout_skeleton.front();
    expect_xy(skeleton.start, 3600, 0);
    expect_xy(skeleton.end, 3900, 0);
    const auto ducts = components<RectangularDuct>(result);
    EXPECT_EQ(ducts[0]->length, 3600);
    EXPECT_EQ(ducts[1]->length, 3100);
    const auto *root = &result.system->dftree().root();
    ASSERT_EQ(root->children().size(), 1);
    EXPECT_NE(dynamic_cast<const RectangularReducer *>(&root->children()[0]->component()), nullptr);
}

TEST_F(NetworkGenerationTest, InlineReducerWithoutSideBranchUsesInletWidthForFallback) {
    for (int step = 15; step >= 10; --step) {
        SCOPED_TRACE(step);
        const double offset = 400.0 * step / 10.0;
        const double length = offset + 300 + 20;
        auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {3000 + length, 0}})});
        value.segmented_lines_infos[1].metadata["width"] = "300";
        const auto result = generate(value);
        const auto reducers = components<RectangularReducer>(result);
        ASSERT_EQ(reducers.size(), 1);
        const auto &skeleton = result.geometry.at(reducers[0]->id).layout_skeleton.front();
        expect_xy(skeleton.start, 3000 + offset, 0);
        expect_xy(skeleton.end, 3300 + offset, 0);
        EXPECT_EQ(reducers[0]->length, 300);
        EXPECT_NEAR(*components<RectangularDuct>(result)[1]->length, 20, 1e-9);
    }
}

TEST_F(NetworkGenerationTest, ReducerOffsetUsesTheSideBranchWidthAndTriesEveryFactor) {
    for (int step = 15; step >= 10; --step) {
        SCOPED_TRACE(step);
        const double offset = 300.0 * step / 10.0;
        const double length = offset + 300 + 10;
        auto value = network({path("main", {{0, 0}, {3000, 0}}), path("continuation", {{3000, 0}, {3000 + length, 0}}),
                              path("branch", {{3000, 0}, {3000, 3000}})});
        value.segmented_lines_infos[0].metadata["width"] = "1050";
        value.segmented_lines_infos[0].metadata["flow"] = "8535";
        value.segmented_lines_infos[1].metadata["width"] = "1025";
        value.segmented_lines_infos[1].metadata["flow"] = "8035";
        value.segmented_lines_infos[2].metadata["width"] = "300";
        value.segmented_lines_infos[2].metadata["flow"] = "500";
        const auto result = generate(value);
        const auto reducers = components<RectangularReducer>(result);
        ASSERT_EQ(reducers.size(), 1);
        const auto &skeleton = result.geometry.at(reducers[0]->id).layout_skeleton.front();
        expect_xy(skeleton.start, 3000 + offset, 0);
        expect_xy(skeleton.end, 3300 + offset, 0);
        EXPECT_NEAR(*components<RectangularDuct>(result)[1]->length, 10, 1e-9);
    }
}

TEST_F(NetworkGenerationTest, ReducerOffsetUsesTheLargerOfTwoSideBranches) {
    for (bool swap : {false, true}) {
        SCOPED_TRACE(swap);
        auto value = network({path("main", {{0, 0}, {3000, 0}}), path("continuation", {{3000, 0}, {7000, 0}}),
                              path("left", {{3000, 0}, {3000, 3000}}), path("right", {{3000, 0}, {3000, -3000}})});
        value.segmented_lines_infos[0].metadata["width"] = "1050";
        value.segmented_lines_infos[1].metadata["width"] = "1025";
        value.segmented_lines_infos[2].metadata["width"] = swap ? "350" : "250";
        value.segmented_lines_infos[3].metadata["width"] = swap ? "250" : "350";
        const auto result = generate(value);
        const auto reducers = components<RectangularReducer>(result);
        ASSERT_EQ(reducers.size(), 1);
        const auto &skeleton = result.geometry.at(reducers[0]->id).layout_skeleton.front();
        expect_xy(skeleton.start, 3525, 0); // 1.5 * 350, not 1.5 * 1050.
        expect_xy(skeleton.end, 3825, 0);
    }
}

TEST_F(NetworkGenerationTest, ReducerFallbackIncludesDownstreamElbowSetback) {
    auto value = network(
        {path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {4440, 0}}), path("c", {{4440, 0}, {4440, 3000}})});
    value.segmented_lines_infos[1].metadata["width"] = "300";
    value.segmented_lines_infos[2].metadata["width"] = "300";
    const auto result = generate(value);
    const auto reducers = components<RectangularReducer>(result);
    ASSERT_EQ(reducers.size(), 1);
    // The 300 mm-wide outlet elbow takes 600 mm. A 1.3 offset is the first fit.
    const auto &skeleton = result.geometry.at(reducers[0]->id).layout_skeleton.front();
    expect_xy(skeleton.start, 3520, 0);
    expect_xy(skeleton.end, 3820, 0);
    EXPECT_NEAR(*components<RectangularDuct>(result)[1]->length, 20, 1e-9);
}

TEST_F(NetworkGenerationTest, RejectsReducerThatLeavesNoDownstreamLength) {
    auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {3700, 0}})});
    value.segmented_lines_infos[1].metadata["width"] = "300";
    restore_network_fixture(application, value);
    try {
        (void)application.prepare_network_generation(value.id, fittings);
        FAIL() << "The downstream duct must reject overlapping fitting allowances";
    } catch (const geometry::PlacementError &error) {
        const std::string message = error.what();
        EXPECT_EQ(message.find("DUCT-002:"), 0u);
        EXPECT_NE(message.find("source length: 700.0 mm"), std::string::npos);
        EXPECT_NE(message.find("inlet setback: 700.0 mm"), std::string::npos);
        EXPECT_NE(message.find("remaining: 0.0 mm"), std::string::npos);
    }
}

TEST_F(NetworkGenerationTest, BuildsPlanElbowAndValidatesEqualDimensions) {
    auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {3000, 3000}})});
    const auto result = generate(value);
    ASSERT_EQ(components<RectangularElbow>(result).size(), 1);
    EXPECT_NEAR(components<RectangularElbow>(result)[0]->angle, std::numbers::pi / 2, 1e-12);
    value.segmented_lines_infos[1].metadata["height"] = "150";
    restore_network_fixture(application, value);
    EXPECT_THROW((void)application.prepare_network_generation(value.id, fittings), std::invalid_argument);
}

TEST_F(NetworkGenerationTest, UsesParentWidthForAutomaticDownstreamDuct) {
    auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {7000, 0}})});
    value.sizing.method = NetworkSizingMethod::EqualVelocity;
    value.segmented_lines_infos[1].metadata = {{"flow", "500"}};
    const auto expected =
        sizing::EqualVelocityDuctSizer{value.sizing.to_sizer_config()}.size_duct(sizing::SizingContext{500, 400});
    const auto result = generate(value);
    const auto ducts = components<RectangularDuct>(result);
    EXPECT_EQ(ducts[1]->width, expected.width);
    EXPECT_EQ(ducts[1]->height, expected.height);
}

TEST_F(NetworkGenerationTest, BuildsPerpendicularShoesAndCapsOnlyMainWithoutContinuation) {
    const auto result = generate(network(
        {path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {3000, 3000}}), path("c", {{3000, 0}, {3000, -3000}})}));
    EXPECT_EQ(components<RectangularShoeTakeoff>(result).size(), 2);
    EXPECT_EQ(components<RectangularEndcap>(result).size(), 1);
    EXPECT_EQ(components<RectangularDuct>(result)[0]->length, 3800);
}

TEST_F(NetworkGenerationTest, StraightContinuationAtCrossingHasTwoShoesAndNoCap) {
    const auto result = generate(network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {7000, 0}}),
                                          path("c", {{3000, -3000}, {3000, 0}, {3000, 3000}})}));
    EXPECT_EQ(components<RectangularShoeTakeoff>(result).size(), 2);
    EXPECT_TRUE(components<RectangularEndcap>(result).empty());
}

TEST_F(NetworkGenerationTest, RejectsSkewBranchJunction) {
    auto value = network(
        {path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {7000, 0}}), path("c", {{3000, 0}, {6000, 3000}})});
    restore_network_fixture(application, value);
    EXPECT_THROW((void)application.prepare_network_generation(value.id, fittings), std::invalid_argument);
}

class TerminalElbowPlacementTest : public NetworkGenerationTest,
                                   public ::testing::WithParamInterface<std::tuple<double, double, double, bool>> {};

TEST_P(TerminalElbowPlacementTest, CentersRectangleOnInsertionAndJoinsDuctAtUpstreamEdge) {
    const auto [angle, radius_ratio, half_length, reversed] = GetParam();
    const double dx = std::cos(angle), dy = std::sin(angle);
    const geometry::Point start{100, 200, -300};
    const geometry::Point insertion{start.x + 4000 * dx, start.y + 4000 * dy, 999};
    auto source = path("a", reversed ? std::vector<geometry::Point>{insertion, start}
                                     : std::vector<geometry::Point>{start, insertion});
    auto value = network({source});
    auto terminal = block("t", L"Terminal", insertion);
    // The block's bounding-box center must not determine elbow placement.
    terminal.bounds = {{insertion.x - 20, insertion.y - 10}, {insertion.x + 100, insertion.y + 50}};
    value.air_terminal_blocks_infos.push_back(
        {"AT-001", terminal, {{"width", "200"}, {"height", "100"}, {"flow", "1000"}}});
    restore_network_fixture(application, value);
    const auto result = application.prepare_network_generation(value.id, {150, 300, radius_ratio});
    const auto elbows = components<RectangularElbow>(result);
    ASSERT_EQ(elbows.size(), 1);
    EXPECT_EQ(elbows[0]->orientation, ElbowOrientation::Downward);
    const auto &rectangle = result.geometry.at(elbows[0]->id);
    ASSERT_EQ(rectangle.primitives.size(), 4);
    const auto &first = std::get<geometry::Line>(rectangle.primitives[0]);
    const auto &opposite = std::get<geometry::Line>(rectangle.primitives[2]);
    expect_xy(first.start, insertion.x - half_length * dx + 200 * dy, insertion.y - half_length * dy - 200 * dx);
    expect_xy(first.end, insertion.x + half_length * dx + 200 * dy, insertion.y + half_length * dy - 200 * dx);
    expect_xy(opposite.start, insertion.x + half_length * dx - 200 * dy, insertion.y + half_length * dy + 200 * dx);
    expect_xy(opposite.end, insertion.x - half_length * dx - 200 * dy, insertion.y - half_length * dy + 200 * dx);
    const auto *duct = components<RectangularDuct>(result)[0];
    ASSERT_TRUE(duct->length);
    EXPECT_NEAR(*duct->length, 4000 - (radius_ratio + 0.5) * 200, 1e-7);
    const auto &duct_axis = result.geometry.at(duct->id).layout_skeleton.at(0);
    const auto &elbow_axis = rectangle.layout_skeleton.at(0);
    expect_xy(duct_axis.end, elbow_axis.start.x, elbow_axis.start.y);
    expect_xy(elbow_axis.start, insertion.x - half_length * dx, insertion.y - half_length * dy);
    expect_xy(elbow_axis.end, insertion.x + half_length * dx, insertion.y + half_length * dy);
    EXPECT_TRUE(result.item_components.contains("AT-001"));
}

INSTANTIATE_TEST_SUITE_P(BranchDirectionsAndRadii, TerminalElbowPlacementTest,
                         ::testing::Values(std::tuple{0., 1., 200., false},
                                           std::tuple{std::numbers::pi / 2, 1.5, 250., false},
                                           std::tuple{std::numbers::pi, 2., 300., false},
                                           std::tuple{-std::numbers::pi / 2, 1.5, 250., false},
                                           std::tuple{std::atan2(4., 3.), 1.5, 250., true},
                                           std::tuple{-std::atan2(4., 3.), 2., 300., true}));

TEST_F(NetworkGenerationTest, InlineEquipmentIsRetainedWithoutCreatingTerminalElbow) {
    auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {7000, 0}})});
    value.air_terminal_blocks_infos.push_back({"AT-001", block("t", L"Terminal", {3000, 0}), {{"flow", "250"}}});
    value.damper_blocks_infos.push_back({"VCD-001", block("d", L"Damper", {3000, 0}), {}});
    const auto result = generate(value);
    EXPECT_TRUE(components<RectangularElbow>(result).empty());
    EXPECT_EQ(result.topology.air_terminals.size(), 1);
    EXPECT_EQ(result.topology.dampers.size(), 1);
}

TEST_F(NetworkGenerationTest, OrientsReversedSourcesFromFreeRootEndpointAndSnapsInXY) {
    auto value = network({path("a", {{3000, 0, 99}, {0, 0, -99}}), path("b", {{7000, 0, 80}, {3003, 0, -80}})});
    const auto topology = TopologyAnalyzer{}.analyze(value);
    ASSERT_EQ(topology.ducts.size(), 2);
    expect_xy(topology.ducts[0].line.start, 0, 0);
    EXPECT_EQ(topology.ducts[0].line.end.x, topology.ducts[1].line.start.x);
    expect_xy(topology.ducts[1].line.end, 7000, 0);
}

TEST_F(NetworkGenerationTest, RejectsPhysicalLoopEvenWhenIdTreeSkippedBackEdges) {
    auto value = network({path("a", {{-3000, 0}, {0, 0}}), path("b", {{0, 0}, {3000, 0}}),
                          path("c", {{3000, 0}, {3000, 3000}}), path("d", {{3000, 3000}, {0, 3000}, {0, 0}})});
    EXPECT_THROW((void)TopologyAnalyzer{}.analyze(value), std::invalid_argument);
}

TEST_F(NetworkGenerationTest, RejectsDisconnectedSegments) {
    auto value = network({path("a", {{0, 0}, {4000, 0}})});
    value.segmented_lines_infos.push_back(
        {"DUCT-002", {{8000, 0}, {12000, 0}}, {{"width", "400"}, {"height", "200"}}, {{"b", 0}}});
    EXPECT_THROW((void)TopologyAnalyzer{}.analyze(value), std::invalid_argument);
}

TEST_F(NetworkGenerationTest, PublishesOnlyOnCommitAndReregistrationInvalidatesResult) {
    auto value = network({path("a", {{0, 0}, {4000, 0}})});
    auto result = generate(value);
    application.commit_network_generation(std::move(result));
    ASSERT_TRUE(application.registered_network_record(value.id).generation);
    const auto system = application.registered_network_record(value.id).generation->system;
    EXPECT_THROW((void)application.prepare_network_generation("missing", fittings), std::invalid_argument);
    EXPECT_EQ(application.registered_network_record(value.id).generation->system, system);
    supply_registration_inputs(value);
    application.register_network(value);
    EXPECT_FALSE(application.registered_network_record(value.id).generation);
}

TEST_F(NetworkGenerationTest, FailedRegenerationKeepsPreviouslyPublishedGeometry) {
    auto value = network({path("a", {{0, 0}, {3000, 0}}), path("b", {{3000, 0}, {4000, 0}})});
    value.segmented_lines_infos[1].metadata["width"] = "300";
    application.commit_network_generation(generate(value));
    const auto previous = application.registered_network_record(value.id).generation->system;
    EXPECT_THROW((void)application.prepare_network_generation(value.id, {150, 1000, 1.5}), geometry::PlacementError);
    EXPECT_EQ(application.registered_network_record(value.id).generation->system, previous);
    application.clear_network_generation(value.id);
    EXPECT_FALSE(application.registered_network_record(value.id).generation);
}

TEST_F(NetworkGenerationTest, SavesSizingConfigurationAndConvertsRoughnessToMetres) {
    auto value = network({path("a", {{0, 0}, {4000, 0}})});
    value.sizing.roughness_mm = 0.2;
    value.sizing.velocity_fpm = 850;
    supply_registration_inputs(value);
    application.register_network(value);
    const auto &saved = application.registered_network(value.id).sizing;
    EXPECT_DOUBLE_EQ(saved.to_sizer_config().roughness, 0.0002);
    EXPECT_DOUBLE_EQ(saved.velocity_fpm, 850);
    value.sizing.increment_mm = 0;
    EXPECT_THROW(application.register_network(value), std::invalid_argument);
    EXPECT_DOUBLE_EQ(application.registered_network(value.id).sizing.velocity_fpm, 850);
}

TEST_F(NetworkGenerationTest, SupportsEveryUiMaterialAndExhaustSystem) {
    for (const auto material : {NetworkMaterial::GalvanizedSteel, NetworkMaterial::StainlessSteel,
                                NetworkMaterial::Aluminum, NetworkMaterial::CarbonSteel}) {
        auto value = network({path("a", {{0, 0}, {4000, 0}})});
        value.material = material;
        value.system_type = NetworkSystemType::Exhaust;
        const auto result = generate(value);
        EXPECT_EQ(result.system->config().system_type, SystemType::Exhaust);
    }
}

TEST_F(NetworkGenerationTest, CannotPublishGeometryPreparedBeforeNetworkModification) {
    auto value = network({path("a", {{0, 0}, {4000, 0}})});
    auto result = generate(value);
    value.segmented_lines_infos[0].metadata["width"] = "500";
    supply_registration_inputs(value);
    application.register_network(value);
    EXPECT_THROW(application.commit_network_generation(std::move(result)), std::invalid_argument);
    EXPECT_FALSE(application.registered_network_record(value.id).generation);
}

TEST_F(NetworkGenerationTest, GeneratesFromActualDiscoveryAndEquipmentSegmentation) {
    auto value = draft({path("a", {{0, 0}, {8000, 0}})});
    value.name = L"Discovered network";
    value.air_terminal_block_names = {L"Terminal"};
    value.damper_block_name = L"Damper";
    value = application.prepare_network(std::move(value),
                                        {block("t", L"Terminal", {8000, 0}), block("d", L"Damper", {4000, 0})});
    ASSERT_EQ(value.segmented_lines_infos.size(), 2);
    for (auto &segment : value.segmented_lines_infos)
        segment.metadata = {{"flow", "1000"}, {"width", "400"}, {"height", "200"}};
    const auto result = generate(value);
    EXPECT_EQ(components<RectangularDuct>(result).size(), 2);
    EXPECT_EQ(components<RectangularElbow>(result).size(), 1);
    EXPECT_EQ(result.topology.air_terminals.size(), 1);
    EXPECT_EQ(result.topology.dampers.size(), 1);
}

class TakeoffSystemGeometryTest : public NetworkGenerationTest,
                                  public ::testing::WithParamInterface<std::tuple<NetworkSystemType, double>> {};

TEST_P(TakeoffSystemGeometryTest, PlacesBothBranchBevelsOnTheSpecifiedMainDuctSide) {
    const auto [type, rotation] = GetParam();
    const geometry::Transform2D transform{{10000, 20000}, rotation};
    const auto source = [&](const char *id, geometry::Point start, geometry::Point end) {
        return path(id, {transform.apply(start), transform.apply(end)});
    };
    auto value = network({source("root", {-3000, 0}, {0, 0}), source("straight", {0, 0}, {3000, 0}),
                          source("left", {0, 0}, {0, 3000}), source("right", {0, 0}, {0, -3000})});
    value.system_type = type;
    const auto result = generate(value);
    const auto shoes = components<RectangularShoeTakeoff>(result);
    ASSERT_EQ(shoes.size(), 2);
    const double bevel_side = type == NetworkSystemType::Supply ? -1 : 1;
    const double mx = std::cos(rotation), my = std::sin(rotation);
    for (const auto *shoe : shoes) {
        const double side = shoe->side == TakeoffSide::Left ? 1 : -1;
        const double bx = -side * my, by = side * mx;
        const auto main_distance = [&](const geometry::Point &p) { return (p.x - 10000) * mx + (p.y - 20000) * my; };
        const auto branch_distance = [&](const geometry::Point &p) { return (p.x - 10000) * bx + (p.y - 20000) * by; };
        int bevels = 0;
        const auto &outline = result.geometry.at(shoe->id);
        for (const auto &primitive : outline.primitives) {
            const auto &edge = std::get<geometry::Line>(primitive);
            const double dm = main_distance(edge.end) - main_distance(edge.start);
            const double db = branch_distance(edge.end) - branch_distance(edge.start);
            if (std::abs(dm) < 1e-6 || std::abs(db) < 1e-6)
                continue;
            ++bevels;
            EXPECT_NEAR(std::abs(dm), 150, 1e-6);
            EXPECT_NEAR(std::abs(db), 150, 1e-6);
            const bool starts_at_main = branch_distance(edge.start) < branch_distance(edge.end);
            const auto &inlet = starts_at_main ? edge.start : edge.end;
            const auto &outlet = starts_at_main ? edge.end : edge.start;
            EXPECT_NEAR(main_distance(inlet), bevel_side * 350, 1e-6);
            EXPECT_NEAR(main_distance(outlet), bevel_side * 200, 1e-6);
            EXPECT_NEAR(branch_distance(inlet), 200, 1e-6);
            EXPECT_NEAR(branch_distance(outlet), 350, 1e-6);
        }
        EXPECT_EQ(bevels, 1);
        const auto &centerline = outline.layout_skeleton.front();
        EXPECT_NEAR(main_distance(centerline.start), 0, 1e-6);
        EXPECT_NEAR(main_distance(centerline.end), 0, 1e-6);
        EXPECT_NEAR(branch_distance(centerline.start), 200, 1e-6);
        EXPECT_NEAR(branch_distance(centerline.end), 350, 1e-6);
    }
}

INSTANTIATE_TEST_SUITE_P(SystemTypesAndRotations, TakeoffSystemGeometryTest,
                         ::testing::Combine(::testing::Values(NetworkSystemType::Supply, NetworkSystemType::Return,
                                                              NetworkSystemType::Exhaust),
                                            ::testing::Values(0., std::numbers::pi / 2, std::numbers::pi,
                                                              -std::numbers::pi / 2)));

} // namespace
} // namespace dsd::application::test
