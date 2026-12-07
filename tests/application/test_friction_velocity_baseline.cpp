#include "application/friction_velocity_service.hpp"
#include "sizing/equal_friction.hpp"
#include <gtest/gtest.h>
#include <iomanip>
#include <iostream>
#include <tuple>

namespace dsd::application::test {
namespace {
DuctNetwork network_with_flow(double flow) {
    DuctNetwork network;
    BlockInfo terminal{};
    terminal.id = "AT-001";
    terminal.metadata["flow"] = std::to_string(flow);
    network.air_terminal_blocks_infos.push_back(terminal);
    return network;
}
using Input = FrictionVelocityInput;
using Case = std::tuple<double, double>;
class FrictionVelocityExactTarget : public ::testing::TestWithParam<Case> {};
TEST_P(FrictionVelocityExactTarget, RequestedLossIsSolvedWithinExistingDiameterPrecision) {
    const auto [flow, requested] = GetParam();
    const auto network = network_with_flow(flow);
    const NetworkSizingConfiguration settings;
    const FrictionVelocityConfiguration conversion;
    const auto result = FrictionVelocityService{}.convert(
        network, settings, Input::HeadLoss, requested, conversion);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    ASSERT_TRUE(result.continuous_diameter_mm);
    ASSERT_TRUE(result.theoretical_head_loss_in_wg_per_100ft);
    ASSERT_TRUE(result.sizing_velocity_fpm);
    EXPECT_DOUBLE_EQ(*result.head_loss_in_wg_per_100ft, requested);
    EXPECT_EQ(result.velocity_fpm, result.sizing_velocity_fpm);

    auto physical = settings;
    physical.air_density_kg_m3 = 1.1180887435024176;
    physical.dynamic_viscosity_pa_s = 1.8891414505869057e-5;
    physical.head_loss_in_wg_per_100ft = requested;
    const auto numerical = physical.to_sizer_config();
    EXPECT_DOUBLE_EQ(numerical.diameter_tolerance_mm, 0.0001);
    EXPECT_DOUBLE_EQ(numerical.friction_tolerance, 1e-10);
    EXPECT_EQ(numerical.dimension_solver_max_iterations, 30);
    EXPECT_EQ(numerical.friction_factor_solver_max_iterations, 80);
    const sizing::EqualFrictionDuctSizer sizer(
        numerical, conversion.reference_air_density_kg_m3);
    const auto loss_at = [&](double diameter_mm) {
        return sizer.pressure_loss_pa_m(flow, diameter_mm) /
            sizing::IN_WG_PER_100_FT_TO_PA_M;
    };
    const double calculated = loss_at(*result.continuous_diameter_mm);
    EXPECT_DOUBLE_EQ(*result.theoretical_head_loss_in_wg_per_100ft, calculated);
    // The shared solver returns the conservative upper diameter bound.
    // A diameter one existing numerical tolerance lower must cross the exact target.
    // This proves the target is not shifted by any fixed loss offset.
    EXPECT_LE(calculated, requested);
    EXPECT_GE(loss_at(*result.continuous_diameter_mm - numerical.diameter_tolerance_mm), requested);

    const auto forward = FrictionVelocityService{}.convert(
        network, settings, Input::Velocity, *result.sizing_velocity_fpm, conversion);
    ASSERT_TRUE(forward.warning.empty()) << forward.warning;
    EXPECT_NEAR(*forward.head_loss_in_wg_per_100ft, calculated, 1e-12);
    std::cout << std::setprecision(12) << "BASELINE," << flow << "," << requested << ","
              << calculated << "," << *result.sizing_velocity_fpm << ","
              << *result.continuous_diameter_mm << "\n";
}
INSTANTIATE_TEST_SUITE_P(RequestedTargets, FrictionVelocityExactTarget, ::testing::Values(
    Case{1200, 0.10}, Case{1200, 0.15}, Case{1200, 0.16}, Case{2000, 0.15}));

TEST(FrictionVelocityBaseline, PreservesContinuousAndRoundedDisplayResults) {
    const auto result = FrictionVelocityService{}.convert(
        network_with_flow(1200), {}, Input::Velocity, 1162.5);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    ASSERT_TRUE(result.continuous_diameter_mm);
    ASSERT_TRUE(result.displayed_diameter_in);
    ASSERT_TRUE(result.flow_area_ft2);
    ASSERT_TRUE(result.actual_velocity_fpm);
    ASSERT_TRUE(result.theoretical_head_loss_in_wg_per_100ft);
    ASSERT_TRUE(result.displayed_head_loss_in_wg_per_100ft);
    EXPECT_DOUBLE_EQ(*result.velocity_fpm, 1162.5);
    EXPECT_DOUBLE_EQ(*result.sizing_velocity_fpm, 1162.5);
    EXPECT_NEAR(*result.continuous_diameter_mm, 349.433199086, 1e-8);
    EXPECT_DOUBLE_EQ(*result.displayed_diameter_in, 13.8);
    EXPECT_NEAR(*result.flow_area_ft2, 1.03868907109, 1e-10);
    EXPECT_NEAR(*result.actual_velocity_fpm, 1155.30242244, 1e-7);
    EXPECT_NEAR(*result.theoretical_head_loss_in_wg_per_100ft, 0.14889318003, 1e-8);
    EXPECT_NEAR(*result.displayed_head_loss_in_wg_per_100ft, 0.14659221742, 1e-8);
    EXPECT_EQ(result.head_loss_in_wg_per_100ft, result.theoretical_head_loss_in_wg_per_100ft);
}
TEST(FrictionVelocityBaseline, ContinuousForwardAndInverseRoundTrip) {
    for (const double flow : {1200.0, 2000.0})
        for (const double velocity : {991.0, 1162.5, 1500.0}) {
            const auto network = network_with_flow(flow);
            const auto forward = FrictionVelocityService{}.convert(network, {}, Input::Velocity, velocity);
            ASSERT_TRUE(forward.warning.empty()) << forward.warning;
            const auto inverse = FrictionVelocityService{}.convert(
                network, {}, Input::HeadLoss, *forward.head_loss_in_wg_per_100ft);
            ASSERT_TRUE(inverse.warning.empty()) << inverse.warning;
            EXPECT_NEAR(*inverse.velocity_fpm, velocity, 0.001);
        }
}
} // namespace
} // namespace dsd::application::test
