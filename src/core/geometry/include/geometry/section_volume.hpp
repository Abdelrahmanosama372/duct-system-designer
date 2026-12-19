#pragma once
#include "geometry/spatial_placement.hpp"
#include <algorithm>
#include <optional>

namespace dsd::geometry {
struct SectionBounds {
    Point3D minimum, maximum;
};

// Section coordinates: X is screen-right, Y is absolute elevation, and
// negative Z is behind the cut. This is a right-handed frame for HLR (+Z view).
class SectionVolume {
    Point3D origin_;
    Vector3D right_, toward_viewer_;
    double width_, depth_;
    std::optional<double> bottom_, top_;

    static bool finite(Point3D p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }

    static double dot(Vector3D a, Vector3D b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

public:
    SectionVolume(Point3D first, Point3D second, double depth, bool reverse = false, std::optional<double> bottom = {},
                  std::optional<double> top = {})
        : depth_(depth), bottom_(bottom), top_(top) {
        if (!finite(first) || !finite(second) || std::abs(first.z - second.z) > 1e-7 || !std::isfinite(depth) ||
            depth <= 0 || (bottom && !std::isfinite(*bottom)) || (top && !std::isfinite(*top)) ||
            (bottom && top && *bottom >= *top))
            throw std::invalid_argument("Invalid section volume");
        width_ = std::hypot(second.x - first.x, second.y - first.y);
        if (!std::isfinite(width_) || width_ <= 1e-7)
            throw std::invalid_argument("Section cut must have distinct endpoints");
        right_ = {(second.x - first.x) / width_, (second.y - first.y) / width_, 0};
        if (reverse)
            right_ = right_ * -1;
        origin_ = reverse ? second : first;
        origin_.z = 0;
        toward_viewer_ = {right_.y, -right_.x, 0};
    }

    Point3D to_section(Point3D world) const {
        const auto delta = world - origin_;
        return {dot(delta, right_), world.z, dot(delta, toward_viewer_)};
    }

    Point3D to_world(Point3D section) const {
        return origin_ + right_ * section.x + Vector3D{0, 0, section.y} + toward_viewer_ * section.z;
    }

    Vector3D right() const {
        return right_;
    }

    Vector3D toward_viewer() const {
        return toward_viewer_;
    }

    double width() const {
        return width_;
    }

    double depth() const {
        return depth_;
    }

    std::optional<double> bottom() const {
        return bottom_;
    }

    std::optional<double> top() const {
        return top_;
    }

    // Broad-phase rejection only. Surviving solids still require exact clipping.
    std::optional<SectionBounds> intersect_bounds(SectionBounds bounds) const {
        if (!finite(bounds.minimum) || !finite(bounds.maximum) || bounds.minimum.x > bounds.maximum.x ||
            bounds.minimum.y > bounds.maximum.y || bounds.minimum.z > bounds.maximum.z)
            throw std::invalid_argument("Invalid section bounds");
        bounds.minimum.x = (std::max)(bounds.minimum.x, 0.0);
        bounds.maximum.x = (std::min)(bounds.maximum.x, width_);
        bounds.minimum.z = (std::max)(bounds.minimum.z, -depth_);
        bounds.maximum.z = (std::min)(bounds.maximum.z, 0.0);
        if (bottom_)
            bounds.minimum.y = (std::max)(bounds.minimum.y, *bottom_);
        if (top_)
            bounds.maximum.y = (std::min)(bounds.maximum.y, *top_);
        if (bounds.maximum.x - bounds.minimum.x <= 1e-7 || bounds.maximum.y - bounds.minimum.y <= 1e-7 ||
            bounds.maximum.z - bounds.minimum.z <= 1e-7)
            return {};
        return bounds;
    }
};
} // namespace dsd::geometry
