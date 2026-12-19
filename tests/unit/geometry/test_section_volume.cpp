#include "geometry/section_volume.hpp"
#include <gtest/gtest.h>
#include <limits>

namespace dsd::geometry {
namespace {
void near(Point3D actual, Point3D expected) {
    EXPECT_NEAR(actual.x, expected.x, 1e-8);
    EXPECT_NEAR(actual.y, expected.y, 1e-8);
    EXPECT_NEAR(actual.z, expected.z, 1e-8);
}

TEST(SectionVolume, MapsAnObliqueCutToScreenCoordinatesWithoutChangingAbsoluteElevation) {
    SectionVolume volume{{100, 200, 15}, {700, 1000, 15}, 2000};
    // Right = (.6,.8,0), into the view = (-.8,.6,0).
    const Point3D world{100 + 300 * .6 - 500 * .8, 200 + 300 * .8 + 500 * .6, 7100};
    near(volume.to_section(world), {300, 7100, -500});
    near(volume.to_world(volume.to_section(world)), world);
    EXPECT_DOUBLE_EQ(volume.width(), 1000);
}

TEST(SectionVolume, ReversingTheViewReversesScreenRightAndTheRetainedSide) {
    SectionVolume forward{{0, 0, 0}, {4000, 0, 0}, 2000};
    SectionVolume reverse{{0, 0, 0}, {4000, 0, 0}, 2000, true};
    near(forward.to_section({1000, 500, 3000}), {1000, 3000, -500});
    near(reverse.to_section({1000, -500, 3000}), {3000, 3000, -500});
    near(reverse.to_world({3000, 3000, -500}), {1000, -500, 3000});
}

TEST(SectionVolume, ClipsBoundsAtEveryFaceAndRejectsOutsideOrTouchingObjects) {
    SectionVolume volume{{0, 0, 0}, {4000, 0, 0}, 2000, false, 4000, 8000};
    const auto clipped = volume.intersect_bounds({{-100, 3500, -2500}, {4500, 8500, 100}});
    ASSERT_TRUE(clipped);
    near(clipped->minimum, {0, 4000, -2000});
    near(clipped->maximum, {4000, 8000, 0});
    EXPECT_FALSE(volume.intersect_bounds({{4100, 5000, -500}, {4500, 6000, -100}}));
    EXPECT_FALSE(volume.intersect_bounds({{4000, 5000, -500}, {4500, 6000, -100}}));
    EXPECT_FALSE(volume.intersect_bounds({{100, 5000, 100}, {500, 6000, 200}}));
    EXPECT_FALSE(volume.intersect_bounds({{100, 9000, -500}, {500, 10000, -100}}));
}

TEST(SectionVolume, MissingLevelsAndLastLevelLeaveTheAppropriateVerticalRangeUnlimited) {
    SectionVolume no_levels{{0, 0, 0}, {4000, 0, 0}, 2000};
    const SectionBounds source{{100, -12000, -1000}, {500, 19000, -100}};
    auto bounds = no_levels.intersect_bounds(source);
    ASSERT_TRUE(bounds);
    near(bounds->minimum, source.minimum);
    near(bounds->maximum, source.maximum);
    SectionVolume last_level{{0, 0, 0}, {4000, 0, 0}, 2000, false, 4000};
    bounds = last_level.intersect_bounds(source);
    ASSERT_TRUE(bounds);
    EXPECT_DOUBLE_EQ(bounds->minimum.y, 4000);
    EXPECT_DOUBLE_EQ(bounds->maximum.y, 19000);
}

TEST(SectionVolume, RejectsInvalidCutsDepthsAndLevelRanges) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW((SectionVolume{{0, 0, 0}, {0, 0, 0}, 100}), std::invalid_argument);
    EXPECT_THROW((SectionVolume{{0, 0, 0}, {100, 0, 1}, 100}), std::invalid_argument);
    EXPECT_THROW((SectionVolume{{0, 0, 0}, {100, 0, 0}, 0}), std::invalid_argument);
    EXPECT_THROW((SectionVolume{{0, 0, 0}, {100, 0, 0}, nan}), std::invalid_argument);
    EXPECT_THROW((SectionVolume{{0, 0, 0}, {100, 0, 0}, 100, false, 8000, 4000}), std::invalid_argument);
}
} // namespace
} // namespace dsd::geometry
