#pragma once
#include "application/duct_network.hpp"
#include "application/project_information.hpp"

namespace dsd::application {
struct LevelBoundary {
    BuildingLevel level;
    std::array<geometry::Point, 4> corners;
};

// CAD coordinates are always projected to XY, including rotated rectangles.
std::array<geometry::Point, 4> connection_rectangle(const SourcePath &path);
geometry::Point rectangle_center(const std::array<geometry::Point, 4> &rectangle);
bool contains_xy(const LevelBoundary &boundary, geometry::Point point, double tolerance);
const LevelBoundary &find_level(const std::vector<LevelBoundary> &boundaries, geometry::Point point, double tolerance);
bool is_indicator_stroke(const SourcePath &path, const RiserConnection &connection, double tolerance);
std::pair<std::string, geometry::Point> connection_attachment(const RiserConnection &connection,
                                                              const std::vector<LineInfo> &segments, double tolerance);
} // namespace dsd::application
