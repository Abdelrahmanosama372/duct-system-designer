#pragma once
#include "autocad/ui/model/ManualSectionRegion.h"
#include <numbers>
#include <vector>

namespace ManualSectionSelection::Appearance {
using Triangle = std::array<Point, 3>;
using HandlePair = std::array<Triangle, 2>;
inline constexpr double HandleTrianglePixels = 5, HandleGapPixels = 2, CornerRadiusMm = 100;
inline constexpr unsigned char FillAlpha = 38; // 15% opacity, approximately 85% transparency.

inline Triangle MakeTriangle(Point center, Point forward, Point normal, double size) {
    const auto across = normal.Cross(forward);
    return {center + forward * size, center - forward * (size * .5) + across * (size * .75),
            center - forward * (size * .5) - across * (size * .75)};
}

// All coordinates are device pixels in a local frame. No region dimension or
// hover/drag state participates in marker sizing.
inline HandlePair PairedHandle(Point projectedDirection) {
    projectedDirection.z = 0;
    const auto forward = projectedDirection.Unit();
    const auto center = forward * (HandleTrianglePixels * .5 + HandleGapPixels);
    auto first = MakeTriangle(center, forward, {0, 0, 1}, HandleTrianglePixels);
    auto second = first;
    for (auto &p : second)
        p = p * -1;
    return {first, second};
}

struct Arrow {
    Point shaftStart, shaftEnd;
    Triangle head;
};

inline Arrow DirectionArrow(Point projectedDirection) {
    projectedDirection.z = 0;
    const auto forward = projectedDirection.Unit();
    // Keep the current head position and extend the 40-pixel shaft outward.
    constexpr double shaftLength = 40, headBaseInset = 21.25;
    return {forward * (headBaseInset - shaftLength), forward * headBaseInset,
            MakeTriangle(forward * (headBaseInset + 5), forward, {0, 0, 1}, 10)};
}

// Compare actual projected edge midpoints, so the label follows the visually
// uppermost edge after rotation, direction reversal, or perspective projection.
inline int TopBoundaryEdge(const std::array<Point, 4> &projectedMidpoints) {
    int top = 0;
    for (int i = 1; i < 4; ++i)
        if (projectedMidpoints[i].y > projectedMidpoints[top].y)
            top = i;
    return top;
}

// One closed, screen-space dash phase across both straight and rounded pieces.
// Fit an integral number of periods to the perimeter to avoid a seam at closure.
inline std::vector<std::pair<Point, Point>> DashedBoundary(const std::vector<Point> &contour,
                                                           const std::vector<Point> &projected) {
    std::vector<std::pair<Point, Point>> result;
    if (contour.size() < 2 || contour.size() != projected.size())
        return result;
    std::vector<double> lengths(contour.size());
    double total = 0;
    for (std::size_t i = 0; i < contour.size(); ++i) {
        const auto delta = projected[(i + 1) % projected.size()] - projected[i];
        lengths[i] = std::hypot(delta.x, delta.y);
        total += lengths[i];
    }
    if (!std::isfinite(total) || total < 1e-8)
        return result;
    const double count = std::clamp(std::round(total / 12.8), 1.0, 8192.0);
    const double period = total / count, dash = period / 1.6;
    double traveled = 0;
    for (std::size_t i = 0; i < contour.size(); ++i) {
        const double length = lengths[i];
        if (length < 1e-8)
            continue;
        const auto delta = contour[(i + 1) % contour.size()] - contour[i];
        const double end = traveled + length;
        for (double index = std::floor(traveled / period); index * period < end; ++index) {
            const double start = (std::max)(traveled, index * period);
            const double stop = (std::min)(end, index * period + dash);
            if (stop > start + 1e-8)
                result.emplace_back(contour[i] + delta * ((start - traveled) / length),
                                    contour[i] + delta * ((stop - traveled) / length));
        }
        traveled = end;
    }
    return result;
}

inline double CornerRadius(const Region &region, double unitsPerMm = 1) {
    return (std::min)({CornerRadiusMm * unitsPerMm, (region.right - region.left) * .5, region.depth * .5});
}

inline bool InsideRoundedRectangle(double x, double y, double width, double depth, double radius) {
    if (x < 0 || y < 0 || x > width || y > depth)
        return false;
    const double dx = (std::max)({radius - x, x - (width - radius), 0.0});
    const double dy = (std::max)({radius - y, y - (depth - radius), 0.0});
    return dx * dx + dy * dy <= radius * radius;
}

inline std::vector<Point> RoundedBoundary(const Region &region, double unitsPerMm = 1) {
    const auto origin = region.Corners()[0], side = region.Side();
    const double width = region.right - region.left, depth = region.depth, radius = CornerRadius(region, unitsPerMm);
    const std::array<Point, 4> centers = {Point{radius, radius, 0}, Point{width - radius, radius, 0},
                                          Point{width - radius, depth - radius, 0}, Point{radius, depth - radius, 0}};
    std::vector<Point> result;
    result.reserve(36);
    for (int corner = 0; corner < 4; ++corner)
        for (int step = 0; step <= 8; ++step) {
            const double angle = std::numbers::pi + (corner + step / 8.0) * std::numbers::pi * .5;
            const double x = centers[corner].x + radius * std::cos(angle);
            const double y = centers[corner].y + radius * std::sin(angle);
            result.push_back(origin + region.axis * x + side * y);
        }
    return result;
}
} // namespace ManualSectionSelection::Appearance
