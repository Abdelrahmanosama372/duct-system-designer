#pragma once
#include "application/network_sizing_configuration.hpp"
#include <vector>

namespace dsd::application {
// Analysis assumptions, independent of the user's eventual drawing fitting settings.
struct NetworkAnalysisConfig {
    double minimum_segment_length_mm = 400;
    double minimum_offset_straight_length_mm = 400;
    std::vector<double> offset_angles_degrees{30, 45, 90};
    double inside_radius_width_ratio = 1;
    double distance_tolerance_mm = 1e-6;
    double flow_absolute_tolerance_cfm = 1e-6;
    double flow_relative_tolerance = 1e-6;
    NetworkSizingConfiguration sizing;
    void validate() const;
};
} // namespace dsd::application
