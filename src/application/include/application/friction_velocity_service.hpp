#pragma once
#include "application/duct_network.hpp"

namespace dsd::application {
enum class FrictionVelocityInput { HeadLoss, Velocity };
struct FrictionVelocityResult {
    // Legacy UI fields: requested loss for HeadLoss input, theoretical loss for Velocity input.
    // velocity_fpm always denotes the sizing/input velocity, never the rounded-diameter velocity.
    std::optional<double> head_loss_in_wg_per_100ft;
    std::optional<double> velocity_fpm;
    std::string warning;
    std::optional<double> continuous_diameter_mm;
    std::optional<double> displayed_diameter_in;
    std::optional<double> flow_area_ft2;
    std::optional<double> sizing_velocity_fpm;
    std::optional<double> actual_velocity_fpm;
    std::optional<double> theoretical_head_loss_in_wg_per_100ft;
    std::optional<double> displayed_head_loss_in_wg_per_100ft;
};

struct FrictionVelocityConfiguration {
    double reference_air_density_kg_m3 = 1.201384753; // McQuay standard-air correction: 0.075 lbm/ft^3
    // Empirically inferred UI compatibility band, NOT a physical or solver tolerance.
    // Inverse synchronization selects its lower-loss edge using the existing numerical solver.
    // One fixed band does not reproduce every McQuay observation. Zero disables the policy;
    // targets at or below the band use the exact continuous target to remain positive.
    double inverse_compatibility_tolerance_in_wg_per_100ft = 0.0011;
};

// Continuous sizing and rounded-diameter display results are intentionally separate.
class FrictionVelocityService {
public:
    [[nodiscard]] FrictionVelocityResult convert(const DuctNetwork& network,
        NetworkSizingConfiguration settings, FrictionVelocityInput input, double value,
        const FrictionVelocityConfiguration& conversion = {}) const;
};
} // namespace dsd::application
