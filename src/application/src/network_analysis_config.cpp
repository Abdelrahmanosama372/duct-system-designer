#include "application/network_analysis_config.hpp"
#include <cmath>
#include <stdexcept>

namespace dsd::application {
void NetworkAnalysisConfig::validate() const {
    const auto positive = [](double value) { return std::isfinite(value) && value > 0; };
    const auto nonnegative = [](double value) { return std::isfinite(value) && value >= 0; };
    if (!positive(minimum_segment_length_mm) || !positive(minimum_offset_straight_length_mm) ||
        !positive(inside_radius_width_ratio) || !nonnegative(distance_tolerance_mm) ||
        !nonnegative(flow_absolute_tolerance_cfm) || !nonnegative(flow_relative_tolerance) ||
        offset_angles_degrees.empty())
        throw std::invalid_argument("Invalid network analysis configuration");
    for (double angle : offset_angles_degrees)
        if (!positive(angle) || angle > 90)
            throw std::invalid_argument("Offset angles must be in (0, 90] degrees");
    (void)sizing.to_sizer_config();
}
} // namespace dsd::application
