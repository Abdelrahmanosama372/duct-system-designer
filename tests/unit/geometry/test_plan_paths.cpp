#include "geometry/plan_paths.hpp"
#include "test_geometry_helpers.hpp"
#include <numbers>
#include <algorithm>
#include <array>
#include <cmath>
namespace dsd::geometry::test {
namespace {
void add_riser_symbol(GeometricRepresentation &representation, Point offset) {
    const Transform2D transform{offset, 0.3};
    const std::array<Point, 4> corners{{transform.apply({-100, -50}), transform.apply({100, -50}),
                                        transform.apply({100, 50}), transform.apply({-100, 50})}};
    for (std::size_t i = 0; i < 4; ++i)
        representation.primitives.push_back(Line{corners[i], corners[(i + 1) % 4]});
    representation.primitives.push_back(Line{corners[0], corners[2]});
    representation.primitives.push_back(Line{corners[1], corners[3]});
}
TEST(PlanPathsTest, SeparatesFloorRectanglesAndCrossesWithoutJoiningDistantSymbols) {
    GeometricRepresentation representation{42, {}, {}};
    add_riser_symbol(representation, {0, 0});
    add_riser_symbol(representation, {10000, 0});
    const auto paths = trace_plan_paths(representation);
    ASSERT_EQ(paths.size(), 6);
    std::size_t edges = 0, closed = 0;
    for (const auto &path : paths) {
        edges += path.edges.size();
        closed += path.closed;
        EXPECT_EQ(path.edges.size(), path.closed ? 4 : 1);
        const bool first_floor = path.edges.front().start.x < 5000;
        for (const auto &edge : path.edges) {
            EXPECT_EQ(edge.start.x < 5000, first_floor);
            EXPECT_EQ(edge.end.x < 5000, first_floor);
        }
    }
    EXPECT_EQ(closed, 2);
    EXPECT_EQ(edges, 12);
    EXPECT_EQ(representation.component_id, 42);
    EXPECT_EQ(representation.primitives.size(), 12);
}
TEST(PlanPathsTest, ReversesArcBulgesWhenConnectingAnUnorderedOutline) {
    GeometricRepresentation representation{
        1,
        {Line{{0, 0}, {1, 0}}, Arc{{0, 1}, {0, 0}, -std::numbers::pi / 2}, Line{{0, 1}, {0, 0}}},
        {}};
    const auto paths = trace_plan_paths(representation);
    ASSERT_EQ(paths.size(), 1);
    EXPECT_TRUE(paths[0].closed);
    ASSERT_EQ(paths[0].edges.size(), 3);
    EXPECT_NEAR(paths[0].edges[1].bulge, std::tan(std::numbers::pi / 8), 1e-12);
    expect_point(paths[0].edges[1].start, {1, 0});
    expect_point(paths[0].edges[1].end, {0, 1});
}
TEST(PlanPathsTest, KeepsSignedCurvedElbowOutlinesAsSingleClosedPaths) {
    RectangularGeometricRepresentationBuilder builder{{150, 300, 1.5}, ductsystem::SystemType::Supply};
    for (const auto angle : {std::numbers::pi / 2, -std::numbers::pi / 2}) {
        const ductsystem::RectangularElbow elbow{1, 500, pressure, material, angle, 400, 200};
        const auto representation = builder.build_elbow(elbow, {{{100, 200}, 0.6}});
        const auto paths = trace_plan_paths(representation);
        ASSERT_EQ(paths.size(), 1);
        EXPECT_TRUE(paths[0].closed);
        ASSERT_EQ(paths[0].edges.size(), 4);
        EXPECT_EQ(std::count_if(paths[0].edges.begin(), paths[0].edges.end(),
                                [](const auto &edge) { return edge.bulge != 0; }),
                  2);
    }
}
TEST(PlanPathsTest, SupportsEmptyGeometryAndIndependentOpenLinesAndArcs) {
    EXPECT_TRUE(trace_plan_paths({1, {}, {}}).empty());
    GeometricRepresentation representation{1,
                                           {Line{{0, 0}, {100, 0}}, Line{{200, 0}, {300, 0}},
                                            Arc{{1000, 0}, {900, 0}, std::numbers::pi / 2}},
                                           {}};
    const auto paths = trace_plan_paths(representation);
    ASSERT_EQ(paths.size(), 3);
    for (const auto &path : paths) {
        EXPECT_FALSE(path.closed);
        EXPECT_EQ(path.edges.size(), 1);
    }
    EXPECT_NEAR(paths.back().edges[0].bulge, std::tan(std::numbers::pi / 8), 1e-12);
}
TEST(PlanPathsTest, UsesXYConnectivityAndProjectsSourceZOutOfOutputPaths) {
    GeometricRepresentation representation{1,
                                           {Line{{0, 0, 10}, {100, 0, 20}},
                                            Line{{100, 0, -30}, {100, 100, 40}},
                                            Line{{100, 100, 50}, {0, 0, -60}}},
                                           {}};
    const auto paths = trace_plan_paths(representation);
    ASSERT_EQ(paths.size(), 1);
    EXPECT_TRUE(paths[0].closed);
    for (const auto &edge : paths[0].edges) {
        EXPECT_EQ(edge.start.z, 0);
        EXPECT_EQ(edge.end.z, 0);
    }
}
} // namespace
} // namespace dsd::geometry::test
