#pragma once
#include <cmath>
#include <map>
#include <stdexcept>

namespace dsd::geometry {
// Dedicated spatial types: source plan Point intentionally discards Z.
struct Vector3D {
    double x = 0, y = 0, z = 0;

    Vector3D operator+(Vector3D b) const {
        return {x + b.x, y + b.y, z + b.z};
    }

    Vector3D operator-(Vector3D b) const {
        return {x - b.x, y - b.y, z - b.z};
    }

    Vector3D operator*(double s) const {
        return {x * s, y * s, z * s};
    }

    double length() const {
        return std::hypot(x, y, z);
    }

    bool operator==(const Vector3D &) const = default;
};

using Point3D = Vector3D;

struct ComponentPlacement3D {
    Point3D origin;
    Vector3D longitudinal_axis, width_axis, height_axis;

    Point3D at(double x, double y = 0, double z = 0) const {
        return origin + longitudinal_axis * x + width_axis * y + height_axis * z;
    }

    static ComponentPlacement3D from_angles(Point3D origin, double yaw, double pitch = 0) {
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) || !std::isfinite(yaw) ||
            !std::isfinite(pitch))
            throw std::invalid_argument("Nonfinite spatial placement");
        return {origin,
                {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)},
                {-std::sin(yaw), std::cos(yaw), 0},
                {-std::cos(yaw) * std::sin(pitch), -std::sin(yaw) * std::sin(pitch), std::cos(pitch)}};
    }
};

using SpatialPlacements = std::map<int, ComponentPlacement3D>;
} // namespace dsd::geometry
