#include "ductsystem/visitors/geometry_3d_constructor.hpp"
#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "geometry/damper_symbol_dimensions.hpp"
#include <numbers>

namespace dsd::ductsystem {
namespace {
double dimension(std::optional<double> value) {
    if (!value || !std::isfinite(*value) || *value <= 0)
        throw std::invalid_argument("3D geometry requires fully sized components");
    return *value;
}
} // namespace
Geometry3DConstructorVisitor::Geometry3DConstructorVisitor(
    const DuctSystem &system, const geometry::SpatialPlacements &placements)
    : system_(system), placements_(placements) {}
void Geometry3DConstructorVisitor::construct() {
    solids_.clear();
    for (auto *node : system_.preorder_traversal())
        node->component().accept(*this);
}

void Geometry3DConstructorVisitor::visit_rectangular_damper(const RectangularDamper &c) {
    using namespace geometry;
    const auto &f = placements_.at(c.id);
    const double w = dimension(c.width), h = dimension(c.height), length = dimension(c.length);
    if (c.type != DamperType::Manual && c.type != DamperType::Motorized)
        throw std::invalid_argument("Invalid damper type");
    const auto section = rectangular_section(f, w, h);
    solids_.push_back({c.id, ExtrudedSolid{{section.begin(), section.end()}, f.longitudinal_axis * length}});
    const double x = length / 2, half = DamperShaftThickness / 2, y = w / 2;
    solids_.push_back({c.id, ExtrudedSolid{{f.at(x - half, y, -half), f.at(x + half, y, -half), f.at(x + half, y, half),
                                            f.at(x - half, y, half)},
                                           f.width_axis * DamperShaftLength}});
    const double outside = y + DamperShaftLength;
    if (c.type == DamperType::Manual) {
        const double a = DamperLeverLength / 2, b = DamperLeverThickness / 2;
        solids_.push_back({c.id, ExtrudedSolid{{f.at(x - a, outside - b, -b), f.at(x + a, outside - b, -b),
                                                f.at(x + a, outside + b, -b), f.at(x - a, outside + b, -b)},
                                               f.height_axis * DamperLeverThickness}});
    } else {
        const double a = DamperActuatorLength / 2, b = DamperActuatorHeight / 2;
        solids_.push_back({c.id, ExtrudedSolid{{f.at(x - a, outside, -b), f.at(x + a, outside, -b),
                                                f.at(x + a, outside, b), f.at(x - a, outside, b)},
                                               f.width_axis * DamperActuatorWidth}});
    }
}

void Geometry3DConstructorVisitor::visit_rectangular_duct(const RectangularDuct &c) {
    const auto &f = placements_.at(c.id);
    auto section = geometry::rectangular_section(f, dimension(c.width), dimension(c.height));
    solids_.push_back({c.id, geometry::ExtrudedSolid{{section.begin(), section.end()},
                                                     f.longitudinal_axis * dimension(c.length)}});
}
void Geometry3DConstructorVisitor::visit_rectangular_elbow(const RectangularElbow &c) {
    const auto &f = placements_.at(c.id);
    const double w = dimension(c.width), h = dimension(c.height);
    const double rho = *c.centerline_radius(system_.config().fittings.elbow_inside_radius_ratio);
    const bool horizontal = c.orientation == ElbowOrientation::Horizontal;
    const double sign =
        horizontal ? (c.angle > 0 ? 1 : -1) : (c.orientation == ElbowOrientation::Upward ? 1 : -1);
    const auto center = horizontal ? f.origin + f.width_axis * (sign * rho)
                                   : f.origin + f.height_axis * (sign * rho);
    const auto axis = horizontal ? f.height_axis * sign : f.width_axis * (-sign);
    solids_.push_back({c.id, geometry::RevolvedSolid{geometry::rectangular_section(f, w, h), center,
                                                     axis, std::abs(c.angle)}});
}
void Geometry3DConstructorVisitor::visit_rectangular_reducer(const RectangularReducer &c) {
    const auto &f = placements_.at(c.id);
    auto outlet = f;
    outlet.width_axis =
        f.width_axis * std::cos(c.outlet_rotation) + f.height_axis * std::sin(c.outlet_rotation);
    outlet.height_axis =
        f.height_axis * std::cos(c.outlet_rotation) - f.width_axis * std::sin(c.outlet_rotation);
    solids_.push_back(
        {c.id,
         geometry::LoftedSolid{
             geometry::rectangular_section(f, dimension(c.inlet_width), dimension(c.inlet_height)),
             geometry::rectangular_section(outlet, dimension(c.outlet_width),
                                           dimension(c.outlet_height), dimension(c.length))}});
}
void Geometry3DConstructorVisitor::visit_rectangular_shoetakeoff(const RectangularShoeTakeoff &c) {
    const auto &f = placements_.at(c.id);
    const double w = dimension(c.width), h = dimension(c.height), l = dimension(c.takeoff_length);
    const bool vertical = c.orientation == TakeoffOrientation::Downward;
    const bool low = vertical ? system_.config().system_type == SystemType::Supply
                              : ((c.side == TakeoffSide::Left) !=
                                 (system_.config().system_type == SystemType::Supply));
    if (vertical) {
        const double a = -h / 2 - (low ? l : 0), b = h / 2 + (low ? 0 : l);
        solids_.push_back(
            {c.id, geometry::ExtrudedSolid{{f.at(0, -w / 2, a), f.at(l, -w / 2, -h / 2),
                                            f.at(l, -w / 2, h / 2), f.at(0, -w / 2, b)},
                                           f.width_axis * w}});
    } else {
        const double a = -w / 2 - (low ? l : 0), b = w / 2 + (low ? 0 : l);
        solids_.push_back(
            {c.id, geometry::ExtrudedSolid{{f.at(0, a, -h / 2), f.at(l, -w / 2, -h / 2),
                                            f.at(l, w / 2, -h / 2), f.at(0, b, -h / 2)},
                                           f.height_axis * h}});
    }
}
void Geometry3DConstructorVisitor::visit_rectangular_endcap(const RectangularEndcap &c) {
    const auto &f = placements_.at(c.id);
    auto section = geometry::rectangular_section(f, dimension(c.width), dimension(c.height));
    // A 1 mm inward slab closes the envelope without extending the run.
    solids_.push_back({c.id, geometry::ExtrudedSolid{{section.begin(), section.end()},
                                                     f.longitudinal_axis * -1}});
}
} // namespace dsd::ductsystem
