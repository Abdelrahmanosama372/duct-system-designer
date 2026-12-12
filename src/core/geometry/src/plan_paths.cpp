#include "geometry/plan_paths.hpp"
#include <algorithm>
#include <cmath>
#include <utility>
namespace dsd::geometry {
std::vector<PlanPath> trace_plan_paths(const GeometricRepresentation &representation) {
    std::vector<PlanEdge> remaining;
    for (const auto &primitive : representation.primitives) {
        if (const auto *line = std::get_if<Line>(&primitive))
            remaining.push_back({{line->start.x, line->start.y}, {line->end.x, line->end.y}, 0});
        else {
            const auto &arc = std::get<Arc>(primitive);
            remaining.push_back({{arc.start.x, arc.start.y}, arc.end(), std::tan(arc.angle / 4)});
        }
    }
    const auto close = [](Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-5; };
    std::vector<PlanPath> result;
    while (!remaining.empty()) {
        PlanPath path{{remaining.front()}, false};
        remaining.erase(remaining.begin());
        const auto first = path.edges.front().start;
        auto current = path.edges.back().end;
        while (!close(current, first)) {
            const auto next =
                std::find_if(remaining.begin(), remaining.end(), [&](const auto &edge) {
                    return close(current, edge.start) || close(current, edge.end);
                });
            if (next == remaining.end())
                break; // Open strokes are valid component geometry.
            const bool reverse = !close(current, next->start);
            path.edges.push_back(
                {current, reverse ? next->start : next->end, reverse ? -next->bulge : next->bulge});
            current = path.edges.back().end;
            remaining.erase(next);
        }
        path.closed = close(current, first);
        result.push_back(std::move(path));
    }
    return result;
}
} // namespace dsd::geometry
