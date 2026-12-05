#include "pressureloss/component_info.hpp"
#include <numbers>
namespace dsd::pressureloss {
void AirProperties::validate() const {
    if (!std::isfinite(density_kg_m3) || density_kg_m3 <= 0 ||
        !std::isfinite(dynamic_viscosity_pa_s) || dynamic_viscosity_pa_s <= 0 ||
        !std::isfinite(roughness_m) || roughness_m < 0)
        throw std::invalid_argument("Invalid pressure-loss air properties");
}
double FlowSection::area_m2() const {
    if (!std::isfinite(width_mm) || !std::isfinite(height_mm) || width_mm <= 0 || height_mm <= 0)
        throw std::invalid_argument("Pressure-loss section requires positive finite dimensions");
    const double area = width_mm / 1000 * (height_mm / 1000);
    if (!std::isfinite(area) || area <= 0)
        throw std::invalid_argument("Section area exceeds numeric range");
    return area;
}
double FlowSection::velocity_m_s() const {
    if (!std::isfinite(flow_cfm) || flow_cfm < 0)
        throw std::invalid_argument("Invalid pressure-loss airflow");
    const double velocity = flow_cfm * (0.3048 * 0.3048 * 0.3048 / 60) / area_m2();
    if (!std::isfinite(velocity))
        throw std::invalid_argument("Section velocity exceeds numeric range");
    return velocity;
}
} // namespace dsd::pressureloss
