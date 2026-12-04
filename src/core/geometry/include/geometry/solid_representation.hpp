#pragma once
#include "geometry/spatial_placement.hpp"
#include <array>
#include <variant>
#include <vector>

namespace dsd::geometry {
using Rectangle3D = std::array<Point3D, 4>;
struct ExtrudedSolid {
    std::vector<Point3D> profile;
    Vector3D direction;
};
struct RevolvedSolid {
    Rectangle3D profile;
    Point3D axis_origin;
    Vector3D axis_direction;
    double angle;
};
struct LoftedSolid {
    Rectangle3D inlet, outlet;
};
using SolidDefinition = std::variant<ExtrudedSolid, RevolvedSolid, LoftedSolid>;
struct SolidRepresentation {
    int component_id;
    SolidDefinition definition;
};
inline Rectangle3D rectangular_section(const ComponentPlacement3D &frame, double width,
                                       double height, double x = 0) {
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0)
        throw std::invalid_argument("Solid section requires positive finite dimensions");
    return {frame.at(x, -width / 2, -height / 2), frame.at(x, width / 2, -height / 2),
            frame.at(x, width / 2, height / 2), frame.at(x, -width / 2, height / 2)};
}
} // namespace dsd::geometry
