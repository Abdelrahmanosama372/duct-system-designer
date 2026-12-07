#pragma once
#include <cmath>
#include <stdexcept>
#include <variant>
namespace dsd::pressureloss {
struct AirProperties {
    double density_kg_m3 = 1.20138475304701; // 0.075 lbm/ft^3
    double dynamic_viscosity_pa_s = 1.8891414505869057e-5;
    double roughness_m = 0.00021336; // 0.0007 ft
    void validate() const;
};
struct FlowSection {
    double width_mm, height_mm, flow_cfm;
    double area_m2() const;
    double velocity_m_s() const;
};
struct DuctPressureLossInfo {
    FlowSection section;
    double length_mm;
};
struct ElbowPressureLossInfo {
    FlowSection section;
    double centerline_radius_mm, angle_radians;
    bool vertical;
};
struct ReducerPressureLossInfo {
    FlowSection inlet, outlet;
    double length_mm;
};
struct ShoeTakeoffPressureLossInfo {
    FlowSection common, branch, straight;
};
using PressureLossComponentInfo =
    std::variant<DuctPressureLossInfo, ElbowPressureLossInfo, ReducerPressureLossInfo,
                 ShoeTakeoffPressureLossInfo>;
enum class ComponentType { Duct, Elbow, Reducer, ShoeTakeoff };
enum class FlowPath { Component, Branch, Straight };
} // namespace dsd::pressureloss
