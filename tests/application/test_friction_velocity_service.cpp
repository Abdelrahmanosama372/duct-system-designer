#include "application/friction_velocity_service.hpp"
#include <gtest/gtest.h>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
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
FrictionVelocityResult convert(double flow, FrictionVelocityInput input, double value,
    FrictionVelocityConfiguration config = {}) {
    NetworkSizingConfiguration settings;
    settings.roughness_mm = 0.21336;
    return FrictionVelocityService{}.convert(network_with_flow(flow), settings, input, value, config);
}
using Input = FrictionVelocityInput;
using Case = std::tuple<double, double, double>;
class McQuayInverseReference : public ::testing::TestWithParam<Case> {};
TEST_P(McQuayInverseReference, OneDecimalSizingVelocity) {
    const auto [flow, target, expected] = GetParam();
    const auto result = convert(flow, Input::HeadLoss, target);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    ASSERT_TRUE(result.sizing_velocity_fpm);
    RecordProperty("flow_cfm", std::to_string(flow));
    RecordProperty("target_loss", std::to_string(target));
    RecordProperty("mcquay_velocity", std::to_string(expected));
    RecordProperty("actual_velocity", std::to_string(*result.sizing_velocity_fpm));
    std::cout << std::setprecision(10) << "MCQUAY," << flow << "," << target << ","
              << expected << "," << *result.sizing_velocity_fpm << "\n";
    // Deliberately strict: the single empirical band cannot match all observations.
    // Do not widen this assertion to hide the remaining McQuay discrepancies.
    EXPECT_NEAR(*result.sizing_velocity_fpm, expected, 0.05);
}
INSTANTIATE_TEST_SUITE_P(Observations, McQuayInverseReference, ::testing::Values(
    Case{1200, 0.10, 989.1}, Case{1200, 0.12, 1063.7}, Case{1200, 0.13, 1098.2},
    Case{1200, 0.14, 1131.1}, Case{1200, 0.15, 1162.5}, Case{1200, 0.151, 1165.6},
    Case{1200, 0.152, 1168.7}, Case{1200, 0.153, 1171.7}, Case{1200, 0.154, 1174.8},
    Case{1200, 0.16, 1192.8}, Case{1200, 0.17, 1221.8}, Case{2000, 0.15, 1317.6}));

TEST(FrictionVelocityService, ContinuousAndRoundedDisplayStagesRemainSeparate) {
    const auto result = convert(1200, Input::Velocity, 1162.5);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    ASSERT_TRUE(result.continuous_diameter_mm);
    ASSERT_TRUE(result.displayed_diameter_in);
    ASSERT_TRUE(result.flow_area_ft2);
    ASSERT_TRUE(result.actual_velocity_fpm);
    ASSERT_TRUE(result.theoretical_head_loss_in_wg_per_100ft);
    ASSERT_TRUE(result.displayed_head_loss_in_wg_per_100ft);
    EXPECT_DOUBLE_EQ(*result.velocity_fpm, 1162.5);
    EXPECT_DOUBLE_EQ(*result.sizing_velocity_fpm, 1162.5);
    EXPECT_NEAR(*result.continuous_diameter_mm, 349.4332, 0.00005);
    EXPECT_NEAR(*result.continuous_diameter_mm / 25.4, 13.75721, 0.000005);
    EXPECT_NEAR(*result.head_loss_in_wg_per_100ft, 0.14889318, 1e-8);
    EXPECT_EQ(result.head_loss_in_wg_per_100ft, result.theoretical_head_loss_in_wg_per_100ft);
    EXPECT_DOUBLE_EQ(*result.displayed_diameter_in, 13.8);
    EXPECT_NEAR(*result.flow_area_ft2, 1.0387, 0.00005);
    EXPECT_NEAR(*result.actual_velocity_fpm, 1155.3, 0.05);
    EXPECT_NEAR(*result.displayed_head_loss_in_wg_per_100ft, 0.147, 0.0005);
    EXPECT_NEAR(*result.displayed_head_loss_in_wg_per_100ft, 0.1465922174, 1e-8);
}
using ForwardCase = std::tuple<double, double, double, double>;
class McQuayForwardReference : public ::testing::TestWithParam<ForwardCase> {};
TEST_P(McQuayForwardReference, TheoreticalAndDisplayedLossAtOneDecimalInch) {
    const auto [input, theoretical, diameter, displayed] = GetParam();
    const auto result = convert(1200, Input::Velocity, input);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    EXPECT_DOUBLE_EQ(*result.velocity_fpm, input);
    EXPECT_NEAR(*result.theoretical_head_loss_in_wg_per_100ft, theoretical, 0.0005);
    EXPECT_DOUBLE_EQ(*result.displayed_diameter_in, diameter);
    EXPECT_NEAR(*result.displayed_head_loss_in_wg_per_100ft, displayed, 0.0005);
}
INSTANTIATE_TEST_SUITE_P(Observations, McQuayForwardReference, ::testing::Values(
    ForwardCase{1162.5, 0.14889318, 13.8, 0.147},
    ForwardCase{1165.6, 0.150, 13.7, 0.152},
    ForwardCase{1168.7, 0.151, 13.7, 0.152},
    ForwardCase{1171.7, 0.152, 13.7, 0.152},
    ForwardCase{1174.8, 0.153, 13.7, 0.152}));

TEST(FrictionVelocityService, InverseSelectsConfiguredLowerLossEdge) {
    const auto assert_lower_edge = [](double target, FrictionVelocityConfiguration config) {
        const auto result = convert(1200, Input::HeadLoss, target, config);
        ASSERT_TRUE(result.warning.empty()) << result.warning;
        EXPECT_DOUBLE_EQ(*result.head_loss_in_wg_per_100ft, target);
        EXPECT_EQ(result.velocity_fpm, result.sizing_velocity_fpm);
        const double lower_loss = target - config.inverse_compatibility_tolerance_in_wg_per_100ft;
        EXPECT_LE(*result.theoretical_head_loss_in_wg_per_100ft, lower_loss);
        // Check the actual diameter bracket, rather than inventing a pressure-loss
        // tolerance: the next diameter one solver tolerance below must exceed the target.
        const auto numerical = NetworkSizingConfiguration{}.to_sizer_config();
        const double narrower_m =
            (*result.continuous_diameter_mm - numerical.diameter_tolerance_mm) / 1000;
        const double flow_m3_s = 1200 * (0.3048 * 0.3048 * 0.3048 / 60);
        const double narrower_velocity = 4 * flow_m3_s /
            (std::acos(-1.0) * narrower_m * narrower_m) / (0.3048 / 60);
        const auto narrower = convert(1200, Input::Velocity, narrower_velocity, config);
        ASSERT_TRUE(narrower.warning.empty()) << narrower.warning;
        EXPECT_GE(*narrower.theoretical_head_loss_in_wg_per_100ft, lower_loss);
    };
    for (const double target : {0.1, 0.15, 0.17}) assert_lower_edge(target, {});
    FrictionVelocityConfiguration config;
    config.inverse_compatibility_tolerance_in_wg_per_100ft = 0.0005;
    assert_lower_edge(0.15, config);
}
TEST(FrictionVelocityService, ZeroBandRestoresContinuousRoundTrip) {
    FrictionVelocityConfiguration config;
    config.inverse_compatibility_tolerance_in_wg_per_100ft = 0;
    for (const double flow : {1200.0, 2000.0})
        for (const double velocity : {991.0, 1162.5, 1500.0}) {
            const auto forward = convert(flow, Input::Velocity, velocity, config);
            ASSERT_TRUE(forward.warning.empty()) << forward.warning;
            const auto inverse = convert(flow, Input::HeadLoss,
                *forward.head_loss_in_wg_per_100ft, config);
            ASSERT_TRUE(inverse.warning.empty()) << inverse.warning;
            EXPECT_NEAR(*inverse.velocity_fpm, velocity, 0.001);
        }
}
TEST(FrictionVelocityService, SmallPositiveTargetsRemainValid) {
    const auto result = convert(1200, Input::HeadLoss, 0.0011);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    EXPECT_NEAR(*result.theoretical_head_loss_in_wg_per_100ft, 0.0011, 1e-8);
}
TEST(FrictionVelocityService, KeepsFlowAggregationAndDoesNotChangeNetworkSettings) {
    auto network = network_with_flow(600);
    network.air_terminal_blocks_infos.push_back(network.air_terminal_blocks_infos.front());
    NetworkSizingConfiguration settings;
    settings.method = NetworkSizingMethod::EqualVelocity;
    settings.air_density_kg_m3 = 1.3;
    settings.dynamic_viscosity_pa_s = 2e-5;
    settings.head_loss_in_wg_per_100ft = 0.2;
    const auto result = FrictionVelocityService{}.convert(network, settings, Input::Velocity, 1162.5);
    const auto reference = convert(1200, Input::Velocity, 1162.5);
    ASSERT_TRUE(result.warning.empty()) << result.warning;
    EXPECT_EQ(result.head_loss_in_wg_per_100ft, reference.head_loss_in_wg_per_100ft);
    EXPECT_EQ(settings.method, NetworkSizingMethod::EqualVelocity);
    EXPECT_DOUBLE_EQ(settings.air_density_kg_m3, 1.3);
    EXPECT_DOUBLE_EQ(settings.dynamic_viscosity_pa_s, 2e-5);
    EXPECT_DOUBLE_EQ(settings.head_loss_in_wg_per_100ft, 0.2);
}
TEST(FrictionVelocityService, ReferenceDensityCorrectionIsAppliedExactlyOnce) {
    FrictionVelocityConfiguration actual_density;
    actual_density.reference_air_density_kg_m3 = 1.1180887435024176;
    const auto uncorrected = convert(1200, Input::Velocity, 991, actual_density);
    const auto corrected = convert(1200, Input::Velocity, 991);
    ASSERT_TRUE(uncorrected.warning.empty()) << uncorrected.warning;
    ASSERT_TRUE(corrected.warning.empty()) << corrected.warning;
    EXPECT_NEAR(*corrected.head_loss_in_wg_per_100ft, 0.0998518221, 1e-8);
    EXPECT_NEAR(*corrected.head_loss_in_wg_per_100ft / *uncorrected.head_loss_in_wg_per_100ft,
        1.201384753 / 1.1180887435024176, 1e-12);
    EXPECT_EQ(corrected.continuous_diameter_mm, uncorrected.continuous_diameter_mm);
}
TEST(FrictionVelocityService, ValidationReturnsWarningsWithoutPartialResults) {
    const auto assert_warning = [](const FrictionVelocityResult& result) {
        EXPECT_FALSE(result.warning.empty());
        EXPECT_FALSE(result.head_loss_in_wg_per_100ft);
        EXPECT_FALSE(result.velocity_fpm);
        EXPECT_FALSE(result.continuous_diameter_mm);
        EXPECT_FALSE(result.displayed_head_loss_in_wg_per_100ft);
    };
    assert_warning(convert(0, Input::HeadLoss, 0.15));
    for (const double value : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN()})
        for (const auto input : {Input::HeadLoss, Input::Velocity})
            assert_warning(convert(1200, input, value));
    auto network = network_with_flow(1200);
    network.air_terminal_blocks_infos.push_back(BlockInfo{});
    assert_warning(FrictionVelocityService{}.convert(network, {}, Input::HeadLoss, 0.15));
    FrictionVelocityConfiguration config;
    for (const double tolerance : {-1.0, std::numeric_limits<double>::infinity(),
                                  std::numeric_limits<double>::quiet_NaN()}) {
        config.inverse_compatibility_tolerance_in_wg_per_100ft = tolerance;
        assert_warning(convert(1200, Input::HeadLoss, 0.15, config));
    }
    config = {};
    config.reference_air_density_kg_m3 = 0;
    assert_warning(convert(1200, Input::HeadLoss, 0.15, config));
}
} // namespace
} // namespace dsd::application::test
