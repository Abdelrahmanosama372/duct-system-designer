#include "application/network_segmentor.hpp"
#include "network_geometry.hpp"
#include "network_identity.hpp"
#include <deque>
#include <numbers>
#include <set>

namespace dsd::application {
namespace {
using namespace detail;

std::vector<Edge> split_edges(const std::vector<Edge> &edges, const std::vector<Point> &locations, double tolerance) {
    std::vector<std::vector<double>> cuts(edges.size(), {0, 1});
    const auto add_cut = [&](std::size_t index, double parameter) {
        const auto point = point_at(edges[index], parameter);
        // Snap cuts near existing endpoints instead of creating tiny extra ducts.
        if (distance(point, edges[index].a) > tolerance && distance(point, edges[index].b) > tolerance)
            cuts[index].push_back(parameter);
    };
    for (std::size_t i = 0; i < edges.size(); ++i) {
        for (const auto &location : locations) {
            if (const auto parameter = projection(location, edges[i], tolerance))
                add_cut(i, *parameter);
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (const auto crossing = junction(edges[i], edges[j], tolerance)) {
                add_cut(i, crossing->first_parameter);
                add_cut(j, crossing->second_parameter);
            }
        }
    }
    std::vector<Edge> pieces;
    for (std::size_t index = 0; index < edges.size(); ++index) {
        auto &parameters = cuts[index];
        const auto &edge = edges[index];
        std::sort(parameters.begin(), parameters.end());
        parameters.erase(std::unique(parameters.begin(), parameters.end(),
                                     [](double a, double b) { return std::abs(a - b) < epsilon; }),
                         parameters.end());
        for (std::size_t i = 1; i < parameters.size(); ++i)
            pieces.push_back({point_at(edge, parameters[i - 1]), point_at(edge, parameters[i]), edge.source});
    }
    return pieces;
}

struct Connections {
    std::vector<std::array<std::size_t, 2>> ports;
    std::vector<std::vector<std::size_t>> incident;
    std::vector<bool> equipment;
};

Connections build_connections(const std::vector<Edge> &pieces, const std::vector<Point> &equipment, double tolerance) {
    std::vector<Point> points;
    for (const auto &edge : pieces) {
        points.push_back(edge.a);
        points.push_back(edge.b);
    }
    const auto clusters = cluster_points(points, tolerance);
    Connections connections;
    connections.incident.resize(clusters.count);
    connections.equipment.resize(clusters.count);
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        const auto a = clusters.ids[2 * i], b = clusters.ids[2 * i + 1];
        connections.ports.push_back({a, b});
        connections.incident[a].push_back(i);
        connections.incident[b].push_back(i);
        for (int end = 0; end < 2; ++end) {
            const auto port = clusters.ids[2 * i + end];
            for (const auto &location : equipment)
                if (distance(points[2 * i + end], location) <= tolerance)
                    connections.equipment[port] = true;
        }
    }
    return connections;
}

struct Chain {
    std::deque<std::size_t> pieces;
    std::array<std::size_t, 2> ports;
    std::array<Point, 2> ends;
};

double turn_angle(const Edge &current, bool current_at_start, const Edge &next, bool next_at_start) {
    const auto from = current_at_start ? current.b : current.a;
    const auto joint = current_at_start ? current.a : current.b;
    const auto start = next_at_start ? next.a : next.b;
    const auto to = next_at_start ? next.b : next.a;
    const double ax = joint.x - from.x, ay = joint.y - from.y;
    const double bx = to.x - start.x, by = to.y - start.y;
    const double cosine = std::clamp((ax * bx + ay * by) / (std::hypot(ax, ay) * std::hypot(bx, by)), -1.0, 1.0);
    return std::acos(cosine) * 180 / std::numbers::pi;
}

void extend_chain(Chain &chain, int side, std::size_t seed, const std::vector<Edge> &pieces,
                  const Connections &connections, std::vector<bool> &consumed, double threshold) {
    auto current = seed;
    while (connections.incident[chain.ports[side]].size() == 2 && !connections.equipment[chain.ports[side]]) {
        const auto &incident = connections.incident[chain.ports[side]];
        const auto next = incident[0] == current ? incident[1] : incident[0];
        if (consumed[next])
            break;
        const bool current_at_start = connections.ports[current][0] == chain.ports[side];
        const bool next_at_start = connections.ports[next][0] == chain.ports[side];
        const double angle = turn_angle(pieces[current], current_at_start, pieces[next], next_at_start);
        if (!std::isfinite(angle) || angle > threshold + epsilon)
            break;
        consumed[next] = true;
        if (side == 0)
            chain.pieces.push_front(next);
        else
            chain.pieces.push_back(next);
        chain.ports[side] = connections.ports[next][next_at_start ? 1 : 0];
        chain.ends[side] = next_at_start ? pieces[next].b : pieces[next].a;
        current = next;
    }
}

LineInfo make_segment(const Chain &chain, const std::vector<Edge> &pieces, const std::vector<LineInfo> &previous,
                      std::size_t &next_id, std::set<std::string> &used_ids, bool preserve_merged) {
    std::vector<SourcePiece> sources;
    for (const auto index : chain.pieces)
        sources.push_back(pieces[index].source);
    const auto old = std::find_if(previous.begin(), previous.end(), [&](const auto &segment) {
        return !segment.sources.empty() && segment.sources.front().source_id == sources.front().source_id &&
               distance(segment.raw_line.start, chain.ends[0]) < epsilon &&
               distance(segment.raw_line.end, chain.ends[1]) < epsilon;
    });
    // Preserve identity and inputs when complete retained segments are merged.
    // One old ID must never be assigned to multiple pieces after a new split.
    auto retained = old;
    if (retained == previous.end() && preserve_merged) {
        const Edge span{chain.ends[0], chain.ends[1], {}};
        retained = std::find_if(previous.begin(), previous.end(), [&](const auto &segment) {
            return !used_ids.contains(segment.id) &&
                   std::any_of(segment.sources.begin(), segment.sources.end(),
                               [&](const auto &source) {
                                   return std::any_of(sources.begin(), sources.end(), [&](const auto &part) {
                                       return source.source_id == part.source_id &&
                                              source.vertex_index == part.vertex_index;
                                   });
                               }) &&
                   projection(segment.raw_line.start, span, epsilon) && projection(segment.raw_line.end, span, epsilon);
        });
    }
    const bool reuse = retained != previous.end() && !used_ids.contains(retained->id);
    const auto id = reuse ? retained->id : network_item_id("DUCT", next_id++);
    const auto metadata = reuse ? retained->metadata : Metadata{{"flow", "0"}, {"width", "AC"}, {"height", "AC"}};
    used_ids.insert(id);
    return {id, geometry::Line{chain.ends[0], chain.ends[1]}, metadata, std::move(sources)};
}
} // namespace

std::vector<LineInfo> NetworkSegmentor::segment(const std::vector<SourcePath> &lines,
                                                const std::vector<geometry::Point> &split_points,
                                                const NetworkProcessingOptions &options,
                                                const std::vector<LineInfo> &previous_segments,
                                                const std::vector<ExcludedSourceSpan> &excluded_spans,
                                                bool defer_minimum_length_validation) const {
    detail::validate(options);
    for (const auto &line : lines)
        if (line.has_curves)
            throw std::invalid_argument("Curved polylines are not supported");
    auto protected_points = split_points;
    // Exclusion endpoints cut source intervals without becoming equipment.
    // Keep genuine input transitions at former junctions.
    if (!excluded_spans.empty()) {
        for (std::size_t i = 0; i < previous_segments.size(); ++i)
            for (std::size_t j = 0; j < i; ++j) {
                if (previous_segments[i].metadata == previous_segments[j].metadata)
                    continue;
                for (const auto &a : {previous_segments[i].raw_line.start, previous_segments[i].raw_line.end})
                    for (const auto &b : {previous_segments[j].raw_line.start, previous_segments[j].raw_line.end})
                        if (distance(a, b) <= options.connection_tolerance_mm)
                            protected_points.push_back(a);
            }
    }
    auto cut_points = protected_points;
    for (const auto &span : excluded_spans) {
        cut_points.push_back(span.raw_line.start);
        cut_points.push_back(span.raw_line.end);
    }
    auto pieces = split_edges(detail::edges(lines), cut_points, options.connection_tolerance_mm);
    // Exclude raw pieces before chaining and minimum-length validation. A new
    // block may split an ignored span into arbitrarily short pieces.
    std::erase_if(pieces, [&](const auto &piece) {
        return std::any_of(excluded_spans.begin(), excluded_spans.end(), [&](const auto &excluded) {
            const bool same_source = excluded.source.source_id == piece.source.source_id &&
                                     excluded.source.vertex_index == piece.source.vertex_index;
            const detail::Edge span{excluded.raw_line.start, excluded.raw_line.end, {}};
            return same_source && detail::projection(piece.a, span, options.connection_tolerance_mm) &&
                   detail::projection(piece.b, span, options.connection_tolerance_mm);
        });
    });
    const auto connections = build_connections(pieces, protected_points, options.connection_tolerance_mm);
    std::vector<bool> consumed(pieces.size());
    std::vector<LineInfo> result;
    auto next_id = detail::next_item_number(previous_segments);
    std::set<std::string> used_ids;
    for (std::size_t seed = 0; seed < pieces.size(); ++seed) {
        if (consumed[seed])
            continue;
        consumed[seed] = true;
        Chain chain{{seed}, connections.ports[seed], {pieces[seed].a, pieces[seed].b}};
        extend_chain(chain, 0, seed, pieces, connections, consumed, options.angle_threshold_degrees);
        extend_chain(chain, 1, seed, pieces, connections, consumed, options.angle_threshold_degrees);
        if (!defer_minimum_length_validation &&
            detail::distance(chain.ends[0], chain.ends[1]) <= options.minimum_segment_length_mm)
            throw std::invalid_argument("Segmentation produced a duct at or below the minimum valid length");
        result.push_back(make_segment(chain, pieces, previous_segments, next_id, used_ids, !excluded_spans.empty()));
        result.back().raw_line.id = static_cast<int>(result.size());
    }
    return result;
}
} // namespace dsd::application
