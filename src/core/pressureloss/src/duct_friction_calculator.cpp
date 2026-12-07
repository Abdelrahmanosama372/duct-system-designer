#include "pressureloss/duct_friction_calculator.hpp"
#include "sizing/errors.hpp"
#include <numbers>
#include <numeric>
namespace dsd::pressureloss {
using sizing::NoSolutionWithinBounds;
using sizing::NumericalConvergenceError;
namespace {
template <class Predicate>
std::pair<double, double> bisect(double lower, double upper, Predicate predicate, double epsilon,
                                 int limit) {
    for (int i = 0; i < limit; ++i) {
        if (upper - lower <= epsilon)
            return {lower, upper};
        const double midpoint = std::midpoint(lower, upper);
        if (predicate(midpoint))
            upper = midpoint;
        else
            lower = midpoint;
    }
    if (upper - lower <= epsilon)
        return {lower, upper};
    throw NumericalConvergenceError("Bisection did not reach the configured tolerance");
}
} // namespace
DuctFrictionCalculator::DuctFrictionCalculator(AirProperties air, double tolerance, int iterations)
    : air_(air), tolerance_(tolerance), max_iterations_(iterations) {
    air_.validate();
    if (!std::isfinite(tolerance_) || tolerance_ <= 0 || iterations <= 0)
        throw std::invalid_argument("Invalid friction solver configuration");
}
double DuctFrictionCalculator::equivalent_diameter_mm(double width, double height) {
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0)
        throw std::invalid_argument("Equivalent diameter requires positive finite dimensions");
    const double diameter = 1.30 * std::pow(width * height, 0.625) / std::pow(width + height, 0.25);
    if (!std::isfinite(diameter) || diameter <= 0)
        throw NumericalConvergenceError("Equivalent diameter exceeds numerical range");
    return diameter;
}
double DuctFrictionCalculator::pressure_loss_pa_m(double flow, double diameter,
    std::optional<double> reference_air_density) const {
    if (reference_air_density && (!std::isfinite(*reference_air_density) || *reference_air_density <= 0))
        throw std::invalid_argument("Reference air density must be positive and finite (kg/m^3)");
    if (!std::isfinite(flow) || flow <= 0)
        throw std::invalid_argument("Flow must be positive and finite");
    if (!std::isfinite(diameter) || diameter <= 0) {
        throw std::invalid_argument("diameter must be positive and finite (mm)");
    }
    const double diameter_m = diameter / 1000;
    const double velocity =
        flow * (0.3048 * 0.3048 * 0.3048 / 60.0) / (std::numbers::pi * diameter_m * diameter_m / 4);
    const double reynolds =
        air_.density_kg_m3 * velocity * diameter_m / air_.dynamic_viscosity_pa_s;
    if (!std::isfinite(reynolds) || reynolds <= 0) {
        throw NumericalConvergenceError("Reynolds number exceeds numerical range");
    }
    const double friction = friction_factor(reynolds, diameter);
    const double actual_velocity_pressure = air_.density_kg_m3 * velocity * velocity / 2;
    const double density_correction = reference_air_density ? *reference_air_density / air_.density_kg_m3 : 1;
    const double loss = friction * actual_velocity_pressure / diameter_m * density_correction;
    if (!std::isfinite(loss)) {
        throw NumericalConvergenceError("Pressure loss exceeds numerical range");
    }
    return loss;
}

double DuctFrictionCalculator::friction_factor(double reynolds, double diameter) const {
    if (!std::isfinite(reynolds) || reynolds <= 0 || !std::isfinite(diameter) || diameter <= 0) {
        throw std::invalid_argument("Reynolds number and diameter must be positive and finite");
    }
    if (reynolds < 2300)
        return 64 / reynolds;
    const double roughness_term = air_.roughness_m / (3.7 * diameter / 1000);
    const auto residual = [roughness_term, reynolds](double x) {
        return x + 2 * std::log10(roughness_term + 2.51 * x / reynolds);
    };
    constexpr double lower = 1e-12;
    if (residual(lower) >= 0) {
        throw NoSolutionWithinBounds("Roughness is too large for the requested diameter");
    }
    double upper = 1;
    bool bracketed = false;
    for (int iteration = 0; iteration < max_iterations_; ++iteration) {
        if (residual(upper) >= 0) {
            bracketed = true;
            break;
        }
        upper *= 2;
    }
    if (!bracketed) {
        throw NumericalConvergenceError("Could not bracket the Colebrook friction factor");
    }
    const double x = bisect(
                         lower, upper, [&residual](double value) { return residual(value) >= 0; },
                         tolerance_, max_iterations_)
                         .first;
    return 1 / (x * x); // Lower x gives a conservative, larger Darcy factor.
}

} // namespace dsd::pressureloss
