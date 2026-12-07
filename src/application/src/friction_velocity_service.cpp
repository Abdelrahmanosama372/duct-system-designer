#include "application/friction_velocity_service.hpp"
#include "application/network_input_resolver.hpp"
#include "sizing/equal_friction.hpp"
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace dsd::application {
FrictionVelocityResult FrictionVelocityService::convert(const DuctNetwork& network,
    NetworkSizingConfiguration settings, FrictionVelocityInput input, double value,
    const FrictionVelocityConfiguration& conversion) const {
    try {
        double flow = 0;
        bool missing_flow = false;
        for (const auto& terminal : network.air_terminal_blocks_infos) {
            const auto terminal_flow = positive_metadata_value(terminal.metadata, "flow");
            if (!terminal_flow) missing_flow = true;
            else flow += *terminal_flow;
        }
        if (!std::isfinite(flow))
            throw std::invalid_argument("Total terminal flow exceeds the numeric range.");
        if (flow <= 0)
            return {{}, {}, "Positive total terminal flow is required to link these values."};
        if (missing_flow)
            return {{}, {}, "Assign a positive flow to every air terminal to synchronize these values."};
        if (!std::isfinite(value) || value <= 0)
            return {{}, {}, "Enter a positive head loss or velocity to synchronize these values."};
        settings.method = NetworkSizingMethod::EqualFriction;
        settings.head_loss_in_wg_per_100ft = input == FrictionVelocityInput::HeadLoss ? value : 0.1;
        // Use McQuay's displayed air properties here to help match its head-loss/velocity
        // outputs. These overrides apply only to this conversion, not network sizing.
        settings.air_density_kg_m3 = 1.1180887435024176; // 0.0698 lbm/ft^3
        settings.dynamic_viscosity_pa_s = 1.8891414505869057e-5; // 0.0457 lbm/(ft*h)
        // Both directions use the same corrected forward loss; Reynolds number retains actual density.
        const sizing::EqualFrictionDuctSizer sizer(settings.to_sizer_config(),
            conversion.reference_air_density_kg_m3);
        const double flow_m3_s = flow * sizing::CFM_TO_M3_S;
        if (input == FrictionVelocityInput::Velocity) {
            const double velocity_m_s = value * sizing::FPM_TO_M_S;
            const double diameter_mm =
                1000 * std::sqrt(4 * flow_m3_s / (std::numbers::pi * velocity_m_s));
            const double head_loss = sizer.pressure_loss_pa_m(flow, diameter_mm) /
                sizing::IN_WG_PER_100_FT_TO_PA_M;
            if (!std::isfinite(head_loss) || head_loss <= 0)
                throw std::invalid_argument("Calculated head loss exceeds the numeric range.");
            return {head_loss, value, {}};
        }
        const double diameter_m = sizer.find_equivalent_diameter(flow) / 1000;
        const double velocity = flow_m3_s /
            (std::numbers::pi * diameter_m * diameter_m / 4) / sizing::FPM_TO_M_S;
        if (!std::isfinite(velocity) || velocity <= 0)
            throw std::invalid_argument("Calculated velocity exceeds the numeric range.");
        return {value, velocity, {}};
    } catch (const std::exception& error) {
        return {{}, {}, error.what()};
    }
}
} // namespace dsd::application
