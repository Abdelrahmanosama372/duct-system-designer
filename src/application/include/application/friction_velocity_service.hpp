#pragma once
#include "application/duct_network.hpp"

namespace dsd::application {
enum class FrictionVelocityInput { HeadLoss, Velocity };
struct FrictionVelocityResult {
    std::optional<double> head_loss_in_wg_per_100ft;
    std::optional<double> velocity_fpm;
    std::string warning;
};

struct FrictionVelocityConfiguration {
    double reference_air_density_kg_m3 = 1.201384753; // McQuay standard-air correction: 0.075 lbm/ft^3
};

// Continuous circular reference, before rectangular dimension rounding.
class FrictionVelocityService {
public:
    [[nodiscard]] FrictionVelocityResult convert(const DuctNetwork& network,
        NetworkSizingConfiguration settings, FrictionVelocityInput input, double value,
        const FrictionVelocityConfiguration& conversion = {}) const;
};
} // namespace dsd::application
