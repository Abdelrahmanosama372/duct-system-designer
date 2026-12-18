#pragma once
#include "geometry/geometric_representation.hpp"

namespace dsd::geometry {
struct PlanEdge {
    Point start, end;
    double bulge = 0; // Signed tan(sweep/4); zero denotes a straight edge.
};

struct PlanPath {
    std::vector<PlanEdge> edges;
    bool closed = false;
};

// A component can contain multiple closed outlines and independent open strokes.
// Coordinates stay in drawing XY; the caller retains component ownership.
std::vector<PlanPath> trace_plan_paths(const GeometricRepresentation &representation);
} // namespace dsd::geometry
