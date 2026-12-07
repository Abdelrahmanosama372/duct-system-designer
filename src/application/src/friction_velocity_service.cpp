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
        if (input != FrictionVelocityInput::HeadLoss && input != FrictionVelocityInput::Velocity)
            throw std::invalid_argument("Unsupported friction/velocity synchronization input.");
        const double compatibility_tolerance = conversion.inverse_compatibility_tolerance_in_wg_per_100ft;
        if (!std::isfinite(compatibility_tolerance) || compatibility_tolerance < 0)
            throw std::invalid_argument("Inverse compatibility tolerance must be finite and non-negative.");

        settings.method = NetworkSizingMethod::EqualFriction;
        const bool inverse = input == FrictionVelocityInput::HeadLoss;
        // Select the lower-loss edge of the empirically inferred compatibility band.
        // Do not change the shared solver's numerical tolerances, and do not bias velocity.
        const double inverse_target = inverse && value > compatibility_tolerance
            ? value - compatibility_tolerance : value;
        settings.head_loss_in_wg_per_100ft = inverse ? inverse_target : 0.1;
        // Use McQuay's displayed air properties here to help match its head-loss/velocity
        // outputs. These overrides apply only to this conversion, not network sizing.
        settings.air_density_kg_m3 = 1.1180887435024176; // 0.0698 lbm/ft^3
        settings.dynamic_viscosity_pa_s = 1.8891414505869057e-5; // 0.0457 lbm/(ft*h)
        // This shared sizer applies the reference-density correction exactly once.
        // Its existing inverse solver evaluates the same corrected forward calculation.
        const sizing::EqualFrictionDuctSizer sizer(settings.to_sizer_config(),
            conversion.reference_air_density_kg_m3);
        const double flow_m3_s = flow * sizing::CFM_TO_M3_S;
        // Circular continuity: Q [CFM] -> m^3/s, V [FPM] -> m/s, D [mm].
        const double diameter_mm = inverse ? sizer.find_equivalent_diameter(flow)
            : 1000 * std::sqrt(4 * flow_m3_s /
                (std::numbers::pi * value * sizing::FPM_TO_M_S));
        const double diameter_m = diameter_mm / 1000;
        const double sizing_velocity = inverse ? flow_m3_s /
            (std::numbers::pi * diameter_m * diameter_m / 4) / sizing::FPM_TO_M_S : value;
        const double theoretical_loss = sizer.pressure_loss_pa_m(flow, diameter_mm) /
            sizing::IN_WG_PER_100_FT_TO_PA_M; // Pa/m -> in. w.c./100 ft
        if (!std::isfinite(sizing_velocity) || sizing_velocity <= 0 ||
            !std::isfinite(theoretical_loss) || theoretical_loss <= 0)
            throw std::invalid_argument("Calculated head loss or velocity exceeds the numeric range.");

        // McQuay display stage only: round circular diameter to the nearest 0.1 inch.
        // Keep continuous sizing values unrounded. One inch is exactly 25.4 mm.
        const double displayed_diameter_in = std::round(diameter_mm / 25.4 * 10) / 10;
        if (!std::isfinite(displayed_diameter_in) || displayed_diameter_in <= 0)
            throw std::invalid_argument("Diameter is too small for a one-decimal-inch display.");
        const double displayed_diameter_m = displayed_diameter_in * 0.0254;
        const double displayed_area_m2 =
            std::numbers::pi * displayed_diameter_m * displayed_diameter_m / 4;
        const double actual_velocity =
            flow_m3_s / displayed_area_m2 / sizing::FPM_TO_M_S;
        // Re-evaluate at the rounded diameter: the shared engine recomputes Reynolds
        // number, Colebrook friction factor, velocity pressure and corrected loss.
        const double displayed_loss = sizer.pressure_loss_pa_m(flow, displayed_diameter_in * 25.4) /
            sizing::IN_WG_PER_100_FT_TO_PA_M;
        if (!std::isfinite(actual_velocity) || actual_velocity <= 0 ||
            !std::isfinite(displayed_loss) || displayed_loss <= 0)
            throw std::invalid_argument("Rounded-diameter display results exceed the numeric range.");

        FrictionVelocityResult result;
        result.head_loss_in_wg_per_100ft = inverse ? value : theoretical_loss;
        result.velocity_fpm = sizing_velocity;
        result.continuous_diameter_mm = diameter_mm;
        result.displayed_diameter_in = displayed_diameter_in;
        result.flow_area_ft2 = displayed_area_m2 / (0.3048 * 0.3048);
        result.sizing_velocity_fpm = sizing_velocity;
        result.actual_velocity_fpm = actual_velocity;
        result.theoretical_head_loss_in_wg_per_100ft = theoretical_loss;
        result.displayed_head_loss_in_wg_per_100ft = displayed_loss;
        return result;
    } catch (const std::exception& error) {
        return {{}, {}, error.what()};
    }
}
} // namespace dsd::application
