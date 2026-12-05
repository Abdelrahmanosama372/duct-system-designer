#pragma once
#include "pressureloss/component_info.hpp"
namespace dsd::pressureloss {
class DuctFrictionCalculator {
  public:
    DuctFrictionCalculator(AirProperties air, double tolerance = 1e-10, int max_iterations = 80);
    static double equivalent_diameter_mm(double width_mm, double height_mm);
    double friction_factor(double reynolds, double diameter_mm) const;
    double pressure_loss_pa_m(double flow_cfm, double diameter_mm) const;

  private:
    AirProperties air_;
    double tolerance_;
    int max_iterations_;
};
} // namespace dsd::pressureloss
