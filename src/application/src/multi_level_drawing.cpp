#include "application/multi_level_drawing.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace dsd::application {
namespace {
double distance(geometry::Point a, geometry::Point b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
} // namespace

std::array<geometry::Point, 4> connection_rectangle(const SourcePath &path) {
    if (!path.closed || path.has_curves || path.vertices.size() != 4)
        throw std::invalid_argument("Select a closed rectangle without curves");
    std::array<geometry::Point, 4> result;
    for (std::size_t i = 0; i < 4; ++i)
        result[i] = {path.vertices[i].x, path.vertices[i].y};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto a = result[i], b = result[(i + 1) % 4], c = result[(i + 2) % 4];
        const double ab = distance(a, b), bc = distance(b, c);
        if (ab <= 1e-6 || bc <= 1e-6 ||
            std::abs((b.x - a.x) * (c.x - b.x) + (b.y - a.y) * (c.y - b.y)) > 1e-6 * ab * bc)
            throw std::invalid_argument("Connection indicator must be rectangular");
    }
    return result;
}

geometry::Point rectangle_center(const std::array<geometry::Point, 4> &rectangle) {
    return {(rectangle[0].x + rectangle[2].x) / 2, (rectangle[0].y + rectangle[2].y) / 2};
}

bool contains_xy(const LevelBoundary &boundary, geometry::Point point, double tolerance) {
    bool positive = false, negative = false;
    for (std::size_t i = 0; i < 4; ++i) {
        const auto a = boundary.corners[i], b = boundary.corners[(i + 1) % 4];
        const double cross = (b.x - a.x) * (point.y - a.y) - (b.y - a.y) * (point.x - a.x);
        const double epsilon = tolerance * distance(a, b);
        positive |= cross > epsilon;
        negative |= cross < -epsilon;
    }
    return !(positive && negative);
}

const LevelBoundary &find_level(const std::vector<LevelBoundary> &boundaries, geometry::Point point, double tolerance) {
    const LevelBoundary *result = nullptr;
    for (const auto &boundary : boundaries) {
        if (!contains_xy(boundary, point, tolerance))
            continue;
        if (result)
            throw std::invalid_argument("Selection belongs to multiple building levels");
        result = &boundary;
    }
    if (!result)
        throw std::invalid_argument("Selection must belong to a saved building level");
    return *result;
}

bool is_indicator_stroke(const SourcePath &path, const RiserConnection &connection, double tolerance) {
    if (path.source_id == connection.source_handle)
        return true;
    if (path.vertices.empty())
        return false;
    const LevelBoundary interior{{}, connection.indicator_outline};
    return std::all_of(path.vertices.begin(), path.vertices.end(),
                       [&](const auto &point) { return contains_xy(interior, point, tolerance); });
}

std::pair<std::string, geometry::Point> connection_attachment(const RiserConnection &connection,
                                                              const std::vector<LineInfo> &segments, double tolerance) {
    std::optional<std::pair<std::string, geometry::Point>> result;
    for (const auto &segment : segments) {
        for (const auto endpoint : {segment.raw_line.start, segment.raw_line.end}) {
            for (std::size_t i = 0; i < 4; ++i) {
                const auto a = connection.indicator_outline[i], b = connection.indicator_outline[(i + 1) % 4];
                const geometry::Point midpoint{(a.x + b.x) / 2, (a.y + b.y) / 2};
                if (distance(endpoint, midpoint) > tolerance)
                    continue;
                if (result)
                    throw std::invalid_argument(connection.id + ": indicator needs exactly one attached duct");
                result = std::pair{segment.id, endpoint};
            }
        }
    }
    if (!result)
        throw std::invalid_argument(connection.id + ": no duct endpoint at an edge midpoint");
    return *result;
}
} // namespace dsd::application
