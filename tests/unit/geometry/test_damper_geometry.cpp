#include "ductsystem/visitors/geometry_constructor.hpp"
#include "geometry/damper_symbol_dimensions.hpp"
#include "test_geometry_helpers.hpp"
#include <numbers>
#include <tuple>

namespace dsd::geometry::test {
namespace {
using namespace ductsystem;

class DamperPlanTest : public ::testing::TestWithParam<std::tuple<DamperType, double>> {};

TEST_P(DamperPlanTest, HousingAndExternalAccessoryRotateWithDuct) {
    const auto [type, angle] = GetParam();
    RectangularGeometricRepresentationBuilder builder{{150, 300, 1}, SystemType::Supply};
    RectangularDamper c{11, 500, pressure, material, type, 400, 200};
    const Transform2D transform{{1200, -700}, angle};
    const auto result = builder.build_damper(c, {transform});
    ASSERT_EQ(result.primitives.size(), type == DamperType::Manual ? 6 : 9);
    for (std::size_t i = 0; i < 4; ++i) {
        const auto &line = std::get<Line>(result.primitives[i]);
        EXPECT_NEAR(line.length(), i % 2 == 0 ? 150 : 400, 1e-7);
        expect_point(line.end, std::get<Line>(result.primitives[(i + 1) % 4]).start);
    }
    expect_line(std::get<Line>(result.primitives[0]), transform.apply({0, -200}), transform.apply({150, -200}));
    expect_line(std::get<Line>(result.primitives[4]), transform.apply({75, 200}),
                transform.apply({75, 200 + DamperShaftLength}));
    ASSERT_EQ(result.layout_skeleton.size(), 1);
    expect_line(result.layout_skeleton[0], transform.apply({0, 0}), transform.apply({150, 0}));
    if (type == DamperType::Manual) {
        EXPECT_NEAR(std::get<Line>(result.primitives[5]).length(), DamperLeverLength, 1e-7);
    } else {
        for (std::size_t i = 5; i < 9; ++i) {
            const auto &edge = std::get<Line>(result.primitives[i]);
            expect_point(edge.end, std::get<Line>(result.primitives[i == 8 ? 5 : i + 1]).start);
        }
    }
}

INSTANTIATE_TEST_SUITE_P(TypesAndOrientations, DamperPlanTest,
                         ::testing::Combine(::testing::Values(DamperType::Manual, DamperType::Motorized),
                                            ::testing::Values(0.0, std::numbers::pi / 2, 0.63)));

TEST(DamperPlanGeometry, VerticalDropShowsFullHousingFootprintAndExternalShaft) {
    RectangularGeometricRepresentationBuilder builder{{150, 300, 1}, SystemType::Supply};
    RectangularDamper c{11, 500, pressure, material, DamperType::Manual, 400, 200};
    c.elevation = ElevationProfile{3000, 2850, -std::numbers::pi / 2, -std::numbers::pi / 2};
    const auto result = builder.build_damper(c, {});
    expect_line(std::get<Line>(result.primitives[0]), {-100, -200}, {100, -200});
    EXPECT_TRUE(result.layout_skeleton.empty());
    EXPECT_NEAR(std::get<Line>(result.primitives[4]).length(), DamperShaftLength, 1e-7);
}

TEST(DamperPlanGeometry, CacheUpdatesWhenTypeOrLengthChanges) {
    RectangularGeometricRepresentationBuilder builder{{150, 300, 1}, SystemType::Supply};
    RectangularDamper c{11, 500, pressure, material, DamperType::Manual, 400, 200};
    EXPECT_EQ(builder.build_damper(c, {}).primitives.size(), 6);
    c.type = DamperType::Motorized;
    c.length = 225;
    const auto result = builder.build_damper(c, {});
    EXPECT_EQ(result.primitives.size(), 9);
    EXPECT_NEAR(result.layout_skeleton.front().length(), 225, 1e-7);
}

TEST(DamperPlanGeometry, RejectsInvalidMutatedDimensions) {
    RectangularGeometricRepresentationBuilder builder{{150, 300, 1}, SystemType::Supply};
    RectangularDamper c{11, 500, pressure, material, DamperType::Manual, 400, 200};
    c.length = 0;
    EXPECT_THROW((void)builder.build_damper(c, {}), GeometryConstructionError);
    c.length = 150;
    c.width.reset();
    EXPECT_THROW((void)builder.build_damper(c, {}), GeometryConstructionError);
}

TEST(DamperPlanGeometry, GeometryVisitorUsesExistingExplicitPlacementFrame) {
    auto node = std::make_shared<SheetMetalNode>(
        std::make_unique<RectangularDamper>(11, 500, pressure, material, DamperType::Manual, 400, 200));
    DuctFittingTree tree{node};
    PlacementContextManager manager{tree, SourceGeometryRepository{{}}, {{11, {Transform2D{{500, 600}, 0}}}}};
    RectangularGeometricRepresentationBuilder builder{{150, 300, 1}, SystemType::Supply};
    GeometryConstructorVisitor visitor{manager, builder};
    visitor.construct();
    ASSERT_TRUE(visitor.representations().contains(11));
    expect_line(visitor.representations().at(11).layout_skeleton.front(), {500, 600}, {650, 600});
}
} // namespace
} // namespace dsd::geometry::test
