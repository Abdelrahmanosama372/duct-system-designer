#include "sizing/equal_friction.hpp"
#include "pressureloss/duct_friction_calculator.hpp"

#include <cmath>
#include <numbers>

namespace dsd::sizing {

EqualFrictionDuctSizer::EqualFrictionDuctSizer(const DuctSizerConfig &config,
                                               std::optional<double> reference_air_density)
    : DuctSizer(config), reference_air_density_(reference_air_density) {
    if (reference_air_density_ && (!std::isfinite(*reference_air_density_) || *reference_air_density_ <= 0))
        throw std::invalid_argument("Reference air density must be positive and finite (kg/m^3)");
    if (!config_.required_head_loss) {
        throw std::invalid_argument("Equal friction sizing requires required_head_loss (in. w.g./100 ft)");
    }
    target_pa_m_ = *config_.required_head_loss * IN_WG_PER_100_FT_TO_PA_M;
    if (!std::isfinite(target_pa_m_) || target_pa_m_ <= 0) {
        throw std::invalid_argument("required_head_loss exceeds numerical range after conversion");
    }
}

DuctDimension EqualFrictionDuctSizer::size_duct(const SizingContext &context) const {
    const double diameter = find_equivalent_diameter(context.flow);
    int width;
    if (context.preferred_width) {
        width = normalize_preferred_width(*context.preferred_width);
    } else {
        const double ratio = config_.aspect_ratio;
        const double height = diameter * std::pow(ratio + 1, 0.25) / (1.30 * std::pow(ratio, 0.625));
        width = normalize_root_width(ratio * height);
    }
    const auto result = find_eqv_rectangular_duct_dimensions(diameter, width);
    if (pressure_loss_pa_m(context.flow, equivalent_diameter(result.width, result.height)) > target_pa_m_) {
        throw NumericalConvergenceError("Rounded dimensions do not meet the friction target");
    }
    return result;
}

double EqualFrictionDuctSizer::find_equivalent_diameter(double flow) const {
    const SizingContext validated(flow);
    const double lower = 20.0;
    const double upper = equivalent_diameter(config_.maximum_duct_dimension, config_.maximum_duct_dimension);
    if (upper < lower || pressure_loss_pa_m(flow, upper) > target_pa_m_) {
        throw NoSolutionWithinBounds("Maximum permitted duct cannot meet the friction target");
    }
    if (pressure_loss_pa_m(flow, lower) <= target_pa_m_)
        return lower;
    return bisect(
               lower, upper,
               [this, flow](double diameter) { return pressure_loss_pa_m(flow, diameter) <= target_pa_m_; },
               config_.diameter_tolerance_mm, config_.dimension_solver_max_iterations)
        .second;
}

double EqualFrictionDuctSizer::pressure_loss_pa_m(double flow, double diameter) const {
    return pressureloss::DuctFrictionCalculator{{config_.air_density, config_.dynamic_viscosity, config_.roughness},
                                                config_.friction_tolerance,
                                                config_.friction_factor_solver_max_iterations}
        .pressure_loss_pa_m(flow, diameter, reference_air_density_);
}

double EqualFrictionDuctSizer::friction_factor(double reynolds, double diameter) const {
    return pressureloss::DuctFrictionCalculator{{config_.air_density, config_.dynamic_viscosity, config_.roughness},
                                                config_.friction_tolerance,
                                                config_.friction_factor_solver_max_iterations}
        .friction_factor(reynolds, diameter);
}

} // namespace dsd::sizing
