#pragma once
#include "application/duct_network.hpp"

namespace dsd::application {
enum class FrictionVelocityInput { HeadLoss, Velocity };
struct FrictionVelocityResult {
    std::optional<double> head_loss_in_wg_per_100ft;
    std::optional<double> velocity_fpm;
    std::string warning;
};

// Continuous circular reference, before rectangular dimension rounding.
class FrictionVelocityService {
public:
    [[nodiscard]] FrictionVelocityResult convert(const DuctNetwork& network,
        NetworkSizingConfiguration settings, FrictionVelocityInput input, double value) const;
};
} // namespace dsd::application
