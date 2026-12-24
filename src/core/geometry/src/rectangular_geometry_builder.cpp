#include "geometry/rectangular_geometry_builder.hpp"
#include "geometry/damper_symbol_dimensions.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>

namespace dsd::geometry {
namespace {

double dimension(const ductsystem::SheetMetalComponent& component,
                 std::optional<double> value, const char* name) {
    if (!value || !std::isfinite(*value) || *value <= 0) {
        throw GeometryConstructionError("Component " + std::to_string(component.id) +
                                        " requires positive finite " + name);
    }
    return *value;
}
std::vector<Primitive2D> polygon(const std::vector<Point>& points) {
    std::vector<Primitive2D> edges;
    for (std::size_t i = 0; i < points.size(); ++i) {
        edges.emplace_back(Line{points[i], points[(i + 1) % points.size()]});
    }
    return edges;
}
Line skeleton(Point start, Point end) { return {start, end, LineType::CenterLine}; }

} // namespace

RectangularGeometricRepresentationBuilder::RectangularGeometricRepresentationBuilder(
    const ductsystem::FittingSizingConfig& config, ductsystem::SystemType system_type)
    : config_(config), system_type_(system_type) {
    if (system_type_ != ductsystem::SystemType::Supply &&
        system_type_ != ductsystem::SystemType::Return &&
        system_type_ != ductsystem::SystemType::Exhaust) {
        throw std::invalid_argument("Invalid geometry system type");
    }
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::place(
    int id, std::vector<double> key, const PlacementContext& context,
    const std::function<GeometricRepresentation()>& factory) {
    if (context.view_type != ViewType::Plan) {
        throw GeometryConstructionError("Only plan geometry is supported");
    }
    if (!keys_.contains(id) || keys_.at(id) != key) {
        auto normalized = std::make_shared<const GeometricRepresentation>(factory());
        normalized_.insert_or_assign(id, std::move(normalized));
        keys_.insert_or_assign(id, std::move(key));
    }
    return normalized_.at(id)->transformed(context.transform);
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::build_damper(const ductsystem::RectangularDamper &c,
                                                                                const PlacementContext &context) {
    if (!c.plan_visible)
        return {c.id, {}, {}};
    const double w = dimension(c, c.width, "width"), h = dimension(c, c.height, "height");
    const double length = dimension(c, c.length, "damper body length");
    if (c.type != ductsystem::DamperType::Manual && c.type != ductsystem::DamperType::Motorized)
        throw GeometryConstructionError("Invalid damper type");
    const double pitch = c.elevation ? c.elevation->inlet_pitch : 0;
    const double projected = length * std::cos(pitch);
    const double allowance = h * std::abs(std::sin(pitch)) / 2;
    return place(c.id, {6, w, h, length, pitch, static_cast<double>(c.type)}, context, [&] {
        auto edges = polygon({{-allowance, -w / 2},
                              {projected + allowance, -w / 2},
                              {projected + allowance, w / 2},
                              {-allowance, w / 2}});
        const double x = projected / 2, y = w / 2 + DamperShaftLength;
        edges.emplace_back(Line{{x, w / 2}, {x, y}});
        if (c.type == ductsystem::DamperType::Manual) {
            edges.emplace_back(Line{{x - DamperLeverLength / 2, y}, {x + DamperLeverLength / 2, y}});
        } else {
            auto actuator = polygon({{x - DamperActuatorLength / 2, y},
                                     {x + DamperActuatorLength / 2, y},
                                     {x + DamperActuatorLength / 2, y + DamperActuatorWidth},
                                     {x - DamperActuatorLength / 2, y + DamperActuatorWidth}});
            edges.insert(edges.end(), actuator.begin(), actuator.end());
        }
        return GeometricRepresentation{c.id, std::move(edges),
                                       projected > 1e-8 ? std::vector<Line>{skeleton({0, 0}, {projected, 0})}
                                                        : std::vector<Line>{}};
    });
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::build_duct(
    const ductsystem::RectangularDuct& c, const PlacementContext& context) {
    if (!c.plan_visible) return {c.id, {}, {}};
    const double width = dimension(c, c.width, "width");
    const double height = dimension(c, c.height, "height");
    const double length = dimension(c, c.length, "length");
    const double pitch = c.elevation ? c.elevation->inlet_pitch : 0;
    if (c.elevation && (std::abs(pitch-c.elevation->outlet_pitch)>1e-10 ||
        std::abs(c.elevation->outlet_cod_mm-c.elevation->inlet_cod_mm-length*std::sin(pitch))>
            1e-6*std::max(1.0,length)))
        throw GeometryConstructionError("Duct elevation profile does not match its length and pitch");
    const double projected = std::abs(std::cos(pitch)) < 1e-10 ? 0 : length * std::cos(pitch);
    const double allowance = height * std::abs(std::sin(pitch)) / 2;
    return place(c.id, {1, width, height, length, pitch}, context, [&] {
        return GeometricRepresentation{c.id,
            polygon({{-allowance, -width / 2}, {projected + allowance, -width / 2},
                     {projected + allowance, width / 2}, {-allowance, width / 2}}),
            projected > 1e-10 ? std::vector<Line>{skeleton({0, 0}, {projected, 0})} : std::vector<Line>{}};
    });
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::build_elbow(
    const ductsystem::RectangularElbow& c, const PlacementContext& context) {
    if (!c.plan_visible) return {c.id, {}, {}};
    const double width = dimension(c, c.width, "width");
    const double height = dimension(c, c.height, "height");
    const double angle = c.angle;
    if (c.orientation != ductsystem::ElbowOrientation::Horizontal &&
        c.orientation != ductsystem::ElbowOrientation::Downward &&
        c.orientation != ductsystem::ElbowOrientation::Upward)
        throw GeometryConstructionError("Invalid elbow orientation");
    if (!std::isfinite(angle) || std::abs(angle) <= 5 * std::numbers::pi / 180 ||
        std::abs(angle) >= 175 * std::numbers::pi / 180) {
        throw GeometryConstructionError("Elbow angle magnitude must be strictly between 5 and 175 degrees");
    }
    if (c.orientation != ductsystem::ElbowOrientation::Horizontal &&
        c.purpose == ductsystem::ElbowPurpose::Run) {
        if (!c.elevation) throw GeometryConstructionError("Vertical run elbows require an elevation profile");
        const double entry = c.elevation->inlet_pitch, exit = c.elevation->outlet_pitch;
        if (std::abs(std::abs(exit-entry)-angle)>1e-10 ||
            (c.orientation==ductsystem::ElbowOrientation::Upward && exit<=entry) ||
            (c.orientation==ductsystem::ElbowOrientation::Downward && exit>=entry))
            throw GeometryConstructionError("Elbow elevation profile does not match its bend");
        const double sign = exit > entry ? 1 : -1;
        const double radius = (config_.elbow_inside_radius_ratio + 0.5) * height;
        const double projected = radius * (std::sin(exit) - std::sin(entry)) / sign;
        const double low = std::min(-height * std::abs(std::sin(entry)) / 2,
                                   projected - height * std::abs(std::sin(exit)) / 2);
        const double high = std::max(height * std::abs(std::sin(entry)) / 2,
                                    projected + height * std::abs(std::sin(exit)) / 2);
        return place(c.id, {2, width, height, angle, entry, exit, 2}, context, [&] {
            return GeometricRepresentation{c.id,
                polygon({{low,-width/2},{high,-width/2},{high,width/2},{low,width/2}}),
                {skeleton({0,0},{projected,0})}};
        });
    }
    if (c.orientation == ductsystem::ElbowOrientation::Downward) {
        if (std::abs(angle - std::numbers::pi / 2) > 1e-10)
            throw GeometryConstructionError("Downward elbows require a 90-degree bend");
        return place(c.id, {2, width, height, angle, 1}, context, [&] {
            const double length = (config_.elbow_inside_radius_ratio + 1) * height;
            // The placement origin is the terminal insertion point, at the rectangle center.
            const double half_length = length / 2;
            return GeometricRepresentation{c.id,
                polygon({{-half_length, -width / 2}, {half_length, -width / 2},
                         {half_length, width / 2}, {-half_length, width / 2}}),
                {skeleton({-half_length, 0}, {half_length, 0})}};
        });
    }
    if (c.orientation != ductsystem::ElbowOrientation::Horizontal)
        throw GeometryConstructionError("Invalid elbow orientation");
    return place(c.id, {2, width, height, angle}, context, [&] {
        const double inside = config_.elbow_inside_radius_ratio * width;
        const double radius = inside + width / 2;
        const double setback = radius * std::tan(std::abs(angle) / 2);
        const double side = angle > 0 ? 1 : -1;
        const Point center{-setback, side * radius};
        const Point inner_start{-setback, side * width / 2};
        const Point outer_start{-setback, -side * width / 2};
        const auto end = [&](double radial) {
            return Point{center.x + side * radial * std::sin(angle),
                         center.y - side * radial * std::cos(angle)};
        };
        return GeometricRepresentation{c.id,
            {Arc{inner_start, center, angle}, Arc{outer_start, center, angle},
             Line{inner_start, outer_start}, Line{end(inside), end(inside + width)}},
            {skeleton({-setback, 0}, {0, 0}),
             skeleton({0, 0}, {setback * std::cos(angle), setback * std::sin(angle)})}};
    });
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::build_shoetakeoff(
    const ductsystem::RectangularShoeTakeoff& c, const PlacementContext& context) {
    if (!c.plan_visible) return {c.id, {}, {}};
    const double width = dimension(c, c.width, "width");
    const double height = dimension(c, c.height, "height");
    const double length = dimension(c, c.takeoff_length, "takeoff_length");
    if (c.side != ductsystem::TakeoffSide::Left && c.side != ductsystem::TakeoffSide::Right) {
        throw GeometryConstructionError("Shoe side must be left or right");
    }
    return place(c.id, {3, width, height, length, static_cast<double>(c.side),
                       static_cast<double>(system_type_)}, context, [&] {
        // Local X follows the branch. Left/right selects the main-axis direction
        // in this frame; supply widens upstream, return/exhaust downstream.
        const bool widen_low_side = (c.side == ductsystem::TakeoffSide::Left) !=
                                   (system_type_ == ductsystem::SystemType::Supply);
        const double low = -width / 2 - (widen_low_side ? length : 0);
        const double high = width / 2 + (widen_low_side ? 0 : length);
        return GeometricRepresentation{c.id,
            polygon({{0, low}, {length, -width / 2}, {length, width / 2}, {0, high}}),
            {skeleton({0, 0}, {length, 0})}};
    });
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::build_reducer(
    const ductsystem::RectangularReducer& c, const PlacementContext& context) {
    if (!c.plan_visible) return {c.id, {}, {}};
    const double inlet = dimension(c, c.inlet_width, "inlet_width");
    const double outlet = dimension(c, c.outlet_width, "outlet_width");
    const double inlet_height = dimension(c, c.inlet_height, "inlet_height");
    const double outlet_height = dimension(c, c.outlet_height, "outlet_height");
    const double length = dimension(c, c.length, "length");
    return place(c.id, {4, inlet, outlet, inlet_height, outlet_height, length}, context, [&] {
        return GeometricRepresentation{c.id,
            polygon({{0, -inlet / 2}, {length, -outlet / 2}, {length, outlet / 2}, {0, inlet / 2}}),
            {skeleton({0, 0}, {length, 0})}};
    });
}

GeometricRepresentation RectangularGeometricRepresentationBuilder::build_endcap(
    const ductsystem::RectangularEndcap& c, const PlacementContext& context) {
    if (!c.plan_visible) return {c.id, {}, {}};
    const double width = dimension(c, c.width, "width");
    const double height = dimension(c, c.height, "height");
    return place(c.id, {5, width, height}, context, [&] {
        return GeometricRepresentation{c.id, {Line{{0, -width / 2}, {0, width / 2}}}, {}};
    });
}

} // namespace dsd::geometry
