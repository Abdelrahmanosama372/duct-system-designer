#pragma once
#include "application/network_topology_analyzer.hpp"
#include "network_geometry.hpp"
#include <set>

namespace dsd::application::detail {
// The pick identifies a source interval after equipment splits a long polyline.
// A shared endpoint does not identify either adjacent interval unambiguously.
inline std::optional<std::string> picked_root_segment(const DuctNetwork &network) {
    if (!network.root_pick_point || !network.root)
        return std::nullopt;
    std::optional<std::string> selected;
    for (const auto &segment : network.segmented_lines_infos) {
        if (std::none_of(segment.sources.begin(), segment.sources.end(),
                         [&](const auto &source) { return source.source_id == network.root->source_id; }))
            continue;
        const auto at = projection(*network.root_pick_point, {segment.raw_line.start, segment.raw_line.end, {}},
                                   network.options.connection_tolerance_mm);
        if (!at)
            continue;
        if (selected)
            return std::nullopt;
        selected = segment.id;
    }
    return selected;
}

// First use a free end on the picked interval. For an interior pick, trace
// simple continuations; a junction blocks inference through another branch.
// No distance or length ranking is used to choose the feeding side.
template <class Ends, class FreePort, class FollowEdge>
std::optional<std::size_t> picked_root_inlet(std::size_t anchor, const std::vector<std::vector<std::size_t>> &incident,
                                             Ends ends, FreePort free_port, FollowEdge follow_edge) {
    const auto endpoints = ends(anchor);
    std::set<std::size_t> direct;
    for (auto port : endpoints)
        if (free_port(port))
            direct.insert(port);
    if (direct.size() == 1)
        return *direct.begin();
    if (!direct.empty())
        return std::nullopt;
    std::set<std::size_t> candidates;
    for (auto port : endpoints) {
        auto previous = anchor;
        std::set<std::size_t> visited{anchor};
        while (true) {
            if (free_port(port)) {
                candidates.insert(port);
                break;
            }
            if (incident[port].size() != 2)
                break;
            const auto next = incident[port][0] == previous ? incident[port][1] : incident[port][0];
            if (!follow_edge(next) || !visited.insert(next).second)
                break;
            const auto edge = ends(next);
            port = edge[0] == port ? edge[1] : edge[0];
            previous = next;
        }
    }
    return candidates.size() == 1 ? std::optional{*candidates.begin()} : std::nullopt;
}

// Ports come from the interpreter's recognized equipment connections, not a
// separate distance/length heuristic. The caller must also have an upstream duct.
inline bool terminal_connected_dangling_duct(std::size_t connection, std::size_t free_end,
                                             const std::vector<std::vector<std::size_t>> &incident,
                                             const std::vector<std::vector<std::string>> &terminals,
                                             const std::vector<bool> &other_components) {
    return incident[connection].size() == 2 && incident[free_end].size() == 1 && terminals[connection].size() == 1 &&
           terminals[free_end].empty() && !other_components[connection] && !other_components[free_end];
}

inline bool has_short_segments(const DuctNetwork &network) {
    return std::any_of(
        network.segmented_lines_infos.begin(), network.segmented_lines_infos.end(),
        [&](const auto &segment) { return segment.raw_line.length() <= network.options.minimum_segment_length_mm; });
}
} // namespace dsd::application::detail
