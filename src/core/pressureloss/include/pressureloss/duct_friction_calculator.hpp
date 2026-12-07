#pragma once
#include "pressureloss/component_info.hpp"
#include <optional>
namespace dsd::pressureloss {
class DuctFrictionCalculator {
  public:
    DuctFrictionCalculator(AirProperties air, double tolerance = 1e-10, int max_iterations = 80);
    static double equivalent_diameter_mm(double width_mm, double height_mm);
    double friction_factor(double reynolds, double diameter_mm) const;
    // Optional reporting-density correction; actual air properties still determine Reynolds number.
    double pressure_loss_pa_m(double flow_cfm, double diameter_mm,
                             std::optional<double> reference_air_density = std::nullopt) const;

  private:
    AirProperties air_;
    double tolerance_;
    int max_iterations_;
};
} // namespace dsd::pressureloss
