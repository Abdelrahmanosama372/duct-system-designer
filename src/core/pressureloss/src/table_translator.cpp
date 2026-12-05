#include "pressureloss/table_translator.hpp"
#include <algorithm>
#include <numbers>
#include <string>
#include <type_traits>
namespace dsd::pressureloss {
double TableTranslator::resolve(std::string_view parameter,
                                const PressureLossComponentInfo &info) const {
    const double value = std::visit(
        [&](const auto &data) -> double {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, ElbowPressureLossInfo>) {
                const double bend = data.vertical ? data.section.height_mm : data.section.width_mm;
                const double perpendicular =
                    data.vertical ? data.section.width_mm : data.section.height_mm;
                (void)data.section.area_m2();
                if (parameter == "radius_to_width_ratio")
                    return data.centerline_radius_mm / bend;
                if (parameter == "height_to_width_ratio")
                    return perpendicular / bend;
                if (parameter == "elbow_angle")
                    return std::abs(data.angle_radians) * 180 / std::numbers::pi;
            } else if constexpr (std::is_same_v<T, ReducerPressureLossInfo>) {
                if (parameter == "outlet_to_inlet_area_ratio")
                    return data.outlet.area_m2() / data.inlet.area_m2();
                if (parameter == "transition_angle") {
                    if (!std::isfinite(data.length_mm) || data.length_mm <= 0)
                        throw std::invalid_argument("Transition length must be positive");
                    return 2 *
                           std::atan(
                               std::max(std::abs(data.outlet.width_mm - data.inlet.width_mm),
                                        std::abs(data.outlet.height_mm - data.inlet.height_mm)) /
                               (2 * data.length_mm)) *
                           180 / std::numbers::pi;
                }
            } else if constexpr (std::is_same_v<T, ShoeTakeoffPressureLossInfo>) {
                if (parameter == "branch_to_common_area_ratio")
                    return data.branch.area_m2() / data.common.area_m2();
                if (parameter == "straight_to_common_area_ratio")
                    return data.straight.area_m2() / data.common.area_m2();
                if (parameter == "branch_to_common_flow_ratio" ||
                    parameter == "straight_to_common_flow_ratio") {
                    if (data.common.flow_cfm <= 0)
                        throw std::invalid_argument(
                            "Takeoff common flow must be positive for lookup");
                    return (parameter == "branch_to_common_flow_ratio" ? data.branch.flow_cfm
                                                                       : data.straight.flow_cfm) /
                           data.common.flow_cfm;
                }
            }
            throw std::invalid_argument("Unsupported table parameter for component: " +
                                        std::string(parameter));
        },
        info);
    if (!std::isfinite(value))
        throw std::invalid_argument("Nonfinite translated table parameter: " +
                                    std::string(parameter));
    return value;
}
} // namespace dsd::pressureloss
