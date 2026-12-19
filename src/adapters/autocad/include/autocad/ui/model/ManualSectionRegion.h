#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace ManualSectionSelection {
struct Point {
    double x = 0, y = 0, z = 0;

    Point operator+(Point b) const {
        return {x + b.x, y + b.y, z + b.z};
    }

    Point operator-(Point b) const {
        return {x - b.x, y - b.y, z - b.z};
    }

    Point operator*(double scale) const {
        return {x * scale, y * scale, z * scale};
    }

    double Dot(Point b) const {
        return x * b.x + y * b.y + z * b.z;
    }

    Point Cross(Point b) const {
        return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x};
    }

    bool Finite() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    Point Unit() const {
        const double length = std::sqrt(Dot(*this));
        if (!Finite() || !std::isfinite(length) || length < 1e-12)
            throw std::invalid_argument("Select two distinct points in the section plane.");
        return *this * (1 / length);
    }
};
enum class Handle { Left, Right, Depth };

// Geometry for the current editor interaction only. Distances are drawing units.
// A fixed axis and independent end coordinates prevent symmetric resizing or
// accidental reversal when a side is dragged past the opposite side.
struct Region {
    Point origin, axis, normal;
    double left = 0, right = 0, depth = 0, minimum = 0;
    int direction = 1;

    static Region Create(Point first, Point second, Point planeNormal, double initialDepth, double minimumSize,
                         int viewingDirection) {
        if (!first.Finite() || !second.Finite() || !std::isfinite(initialDepth) || !std::isfinite(minimumSize) ||
            minimumSize <= 0 || initialDepth < minimumSize)
            throw std::invalid_argument("The section dimensions must be positive and finite.");
        const Point normal = planeNormal.Unit();
        const Point delta = second - first;
        const Point planar = delta - normal * delta.Dot(normal);
        const double width = std::sqrt(planar.Dot(planar));
        if (width < minimumSize)
            throw std::invalid_argument("The section cut is too short. Specify two distinct points.");
        return {first, planar.Unit(), normal, 0, width, initialDepth, minimumSize, viewingDirection};
    }

    Point Side() const {
        return normal.Cross(axis) * (direction == 0 ? 1.0 : -1.0);
    }

    std::array<Point, 4> Corners() const {
        const auto a = origin + axis * left, b = origin + axis * right, offset = Side() * depth;
        return {a, b, b + offset, a + offset};
    }

    std::array<Point, 3> Handles() const {
        const auto c = Corners();
        return {(c[0] + c[3]) * .5, (c[1] + c[2]) * .5, (c[2] + c[3]) * .5};
    }

    Point HandleDirection(Handle handle) const {
        return handle == Handle::Depth ? Side() : axis * (handle == Handle::Left ? -1.0 : 1.0);
    }

    void Resize(Handle handle, Point position) {
        if (!position.Finite())
            return;
        if (handle == Handle::Left)
            left = (std::min)((position - origin).Dot(axis), right - minimum);
        else if (handle == Handle::Right)
            right = (std::max)((position - origin).Dot(axis), left + minimum);
        else
            depth = (std::max)((position - origin).Dot(Side()), minimum);
    }
};
} // namespace ManualSectionSelection
