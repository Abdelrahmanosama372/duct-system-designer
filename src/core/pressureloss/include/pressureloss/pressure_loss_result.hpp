#pragma once
#include "pressureloss/component_info.hpp"
#include <string>
#include <vector>

namespace dsd::pressureloss {
struct TableCoefficient {
    std::string role, table_id;
    double value;
};

struct ComponentPressureLoss {
    int component_id = -1;
    FlowPath flow_path = FlowPath::Component;
    double flow_cfm = 0;
    double reference_velocity_m_s = 0;
    double velocity_energy_m2_s2 = 0; // V²/2; density is intentionally excluded.
    double air_density_kg_m3 = 0;
    double loss_coefficient = 0;
    double pressure_loss_pa = 0;
    std::vector<TableCoefficient> table_coefficients;
};
} // namespace dsd::pressureloss
