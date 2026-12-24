#include "application/multi_level_topology.hpp"
#include "application/multi_level_drawing.hpp"
#include "application/network_input_resolver.hpp"
#include "network_geometry.hpp"
#include "network_topology_exclusions.hpp"
#include <deque>
#include <set>

namespace dsd::application {
NetworkTopology MultiLevelTopologyAnalyzer::analyze(const DuctNetwork &network, TopologyLoopPolicy policy) const {
    if (!network.multi_level || !network.root || network.root->vertices.size() < 2)
        throw std::invalid_argument("Multi-level root is missing");
    detail::validate(network.options);
    const auto tolerance = network.options.connection_tolerance_mm;

    struct Edge {
        DuctInfo info;
        std::size_t a, b;
    };

    std::vector<Edge> edges;
    std::vector<geometry::Point> ports;
    std::map<std::string, std::size_t> by_id;
    std::map<std::string, std::string> membership;
    std::map<std::string, const LevelNetwork *> levels;
    for (const auto &level : network.multi_level->levels) {
        if (!std::isfinite(level.floor_elevation_mm) || !levels.emplace(level.level_id, &level).second)
            throw std::invalid_argument("Invalid or duplicate participating level");
        for (const auto &id : level.item_ids)
            if (!membership.emplace(id, level.level_id).second)
                throw std::invalid_argument("An item belongs to more than one level");
        std::vector<const LineInfo *> segments;
        std::vector<geometry::Point> points;
        for (const auto &segment : network.segmented_lines_infos)
            if (std::find(level.item_ids.begin(), level.item_ids.end(), segment.id) != level.item_ids.end()) {
                segments.push_back(&segment);
                points.push_back(segment.raw_line.start);
                points.push_back(segment.raw_line.end);
            }
        const auto clusters = detail::cluster_points(points, tolerance);
        const auto base = ports.size();
        ports.resize(base + clusters.count);
        for (std::size_t i = 0; i < points.size(); ++i)
            ports[base + clusters.ids[i]] = points[i];
        for (std::size_t i = 0; i < segments.size(); ++i) {
            const auto &s = *segments[i];
            if (s.id.empty() || !by_id.emplace(s.id, edges.size()).second)
                throw std::invalid_argument("Duplicate duct ID");
            auto w = positive_metadata_value(s.metadata, "width"), h = positive_metadata_value(s.metadata, "height");
            if (!w || !h) {
                w.reset();
                h.reset();
            }
            const auto a = base + clusters.ids[2 * i], b = base + clusters.ids[2 * i + 1];
            DuctInfo info{s.id, 0, {ports[a], ports[b]}, positive_metadata_value(s.metadata, "flow").value_or(0), w, h,
                          {},   {}};
            info.axis = HorizontalDuctAxis{level.level_id};
            edges.push_back({std::move(info), a, b});
        }
    }
    if (by_id.size() != network.segmented_lines_infos.size())
        throw std::invalid_argument("Duct is missing level membership");

    struct Attachment {
        std::size_t port;
        const RiserConnection *connection;
    };

    std::map<std::string, Attachment> attachments;
    for (const auto &riser : network.multi_level->risers) {
        for (const auto &connection : riser.connections) {
            std::vector<LineInfo> local;
            for (const auto &s : network.segmented_lines_infos)
                if (membership.at(s.id) == connection.level_id)
                    local.push_back(s);
            const auto [id, endpoint] = connection_attachment(connection, local, tolerance);
            const auto &edge = edges.at(by_id.at(id));
            const auto port = detail::distance(ports[edge.a], endpoint) <= tolerance ? edge.a : edge.b;
            if (!attachments.emplace(connection.id, Attachment{port, &connection}).second)
                throw std::invalid_argument("Duplicate riser connection ID");
        }
        for (const auto &span : riser.spans) {
            const auto belongs = [&](const std::string &id) {
                return std::any_of(riser.connections.begin(), riser.connections.end(),
                                   [&](const auto &connection) { return connection.id == id; });
            };
            if (span.id.empty() || !belongs(span.upper_connection_id) || !belongs(span.lower_connection_id))
                throw std::invalid_argument("A span must reference two connections of its own riser");
            const auto &upper = attachments.at(span.upper_connection_id);
            const auto &lower = attachments.at(span.lower_connection_id);
            const double from = levels.at(upper.connection->level_id)->floor_elevation_mm;
            const double to = levels.at(lower.connection->level_id)->floor_elevation_mm;
            if (from <= to)
                throw std::invalid_argument("Risers must feed from higher to lower levels");
            auto w = positive_metadata_value(span.inputs, "width"), h = positive_metadata_value(span.inputs, "height");
            if (!w || !h) {
                w.reset();
                h.reset();
            }
            if (!by_id.emplace(span.id, edges.size()).second)
                throw std::invalid_argument("Duplicate span ID");
            DuctInfo info{span.id,
                          0,
                          {ports[upper.port], ports[lower.port]},
                          positive_metadata_value(span.inputs, "flow").value_or(0),
                          w,
                          h,
                          {},
                          {}};
            info.axis = VerticalDuctAxis{riser.id, span.upper_connection_id, span.lower_connection_id, from, to};
            edges.push_back({std::move(info), upper.port, lower.port});
        }
    }
    std::vector<std::vector<std::size_t>> incident(ports.size());
    for (std::size_t i = 0; i < edges.size(); ++i) {
        incident[edges[i].a].push_back(i);
        incident[edges[i].b].push_back(i);
    }
    std::set<std::string> equipment_ids;
    const auto validate_equipment = [&](const auto &blocks) {
        for (const auto &block : blocks)
            if (block.id.empty() || by_id.contains(block.id) || !membership.contains(block.id) ||
                !equipment_ids.insert(block.id).second)
                throw std::invalid_argument("Equipment requires unique IDs and level membership");
    };
    validate_equipment(network.air_terminal_blocks_infos);
    validate_equipment(network.damper_blocks_infos);
    std::map<std::string, std::vector<std::size_t>> equipment_ports;
    std::vector<std::vector<std::string>> terminals(ports.size());
    std::vector<bool> other_components(ports.size());
    for (const auto &[id, attachment] : attachments)
        other_components[attachment.port] = true;
    const auto recognize = [&](const auto &blocks, bool terminal) {
        for (const auto &block : blocks) {
            auto &recognized = equipment_ports[block.id];
            for (std::size_t port = 0; port < ports.size(); ++port) {
                if (detail::distance(ports[port], block.raw_block.insertion) > tolerance)
                    continue;
                if (std::any_of(incident[port].begin(), incident[port].end(), [&](const auto index) {
                        const auto *axis = std::get_if<HorizontalDuctAxis>(&edges[index].info.axis);
                        return axis && axis->level_id == membership.at(block.id);
                    }))
                    recognized.push_back(port);
            }
            for (auto port : recognized) {
                if (terminal && recognized.size() == 1)
                    terminals[port].push_back(block.id);
                else
                    other_components[port] = true; // Ambiguous attachments are never auto-excluded.
            }
        }
    };
    recognize(network.air_terminal_blocks_infos, true);
    recognize(network.damper_blocks_infos, false);
    const auto picked_root = detail::picked_root_segment(network);
    std::optional<std::size_t> inlet;
    for (const auto &segment : network.segmented_lines_infos) {
        if (std::none_of(segment.sources.begin(), segment.sources.end(),
                         [&](const auto &s) { return s.source_id == network.root->source_id; }))
            continue;
        const auto &edge = edges[by_id.at(segment.id)];
        for (auto port : {edge.a, edge.b}) {
            if (incident[port].size() != 1)
                continue;
            const bool occupied = std::any_of(
                network.air_terminal_blocks_infos.begin(), network.air_terminal_blocks_infos.end(), [&](const auto &b) {
                    return membership.at(b.id) == membership.at(segment.id) &&
                           detail::distance(b.raw_block.insertion, ports[port]) <= tolerance;
                });
            if (occupied)
                continue;
            if (!inlet || detail::distance(ports[port], network.root->vertices.front()) <= tolerance)
                inlet = port;
        }
    }
    if (picked_root) {
        const auto anchor = by_id.at(*picked_root);
        const auto &level = std::get<HorizontalDuctAxis>(edges[anchor].info.axis).level_id;
        const auto picked_inlet = detail::picked_root_inlet(
            anchor, incident, [&](std::size_t index) { return std::array{edges[index].a, edges[index].b}; },
            [&](std::size_t port) {
                return incident[port].size() == 1 && terminals[port].empty() && !other_components[port];
            },
            [&](std::size_t index) {
                const auto *axis = std::get_if<HorizontalDuctAxis>(&edges[index].info.axis);
                return axis && axis->level_id == level;
            });
        if (picked_inlet)
            inlet = picked_inlet;
    }
    if (!inlet)
        throw std::invalid_argument("Root needs a free endpoint");
    NetworkTopology result;

    struct Visit {
        std::size_t port;
        std::optional<std::size_t> parent;
    };

    std::deque<Visit> pending{{*inlet, {}}};
    std::set<std::size_t> visited, used;
    std::map<std::size_t, std::size_t> incoming;
    while (!pending.empty()) {
        const auto [port, parent] = pending.front();
        pending.pop_front();
        if (!visited.insert(port).second) {
            if (policy == TopologyLoopPolicy::Reject)
                throw std::invalid_argument("Multi-level network contains a loop");
            continue;
        }
        if (parent)
            incoming[port] = *parent;
        for (auto index : incident[port]) {
            if (!used.insert(index).second)
                continue;
            const auto &edge = edges[index];
            const auto next = edge.a == port ? edge.b : edge.a;
            if (std::holds_alternative<VerticalDuctAxis>(edge.info.axis) && edge.a != port)
                throw std::invalid_argument("Only highest-level downward riser feeds are supported");
            if (parent && std::holds_alternative<HorizontalDuctAxis>(edge.info.axis) &&
                detail::terminal_connected_dangling_duct(port, next, incident, terminals, other_components)) {
                if (picked_root && edge.info.id == *picked_root)
                    throw std::invalid_argument("The selected root interval conflicts with the inferred inlet; "
                                                "pick the feeding portion of the root source again");
                result.exclusions.push_back(
                    {edge.info.id, TopologyExclusionReasons::TerminalConnectedDanglingDuct, terminals[port].front()});
                continue;
            }
            auto info = edge.info;
            info.component_id = static_cast<int>(result.ducts.size());
            info.parent = parent;
            info.line = {ports[port], ports[next], geometry::LineType::CenterLine, info.component_id};
            if (std::holds_alternative<HorizontalDuctAxis>(info.axis) &&
                info.line.length() <= network.options.minimum_segment_length_mm)
                throw std::invalid_argument(info.id + ": duct is too short after endpoint snapping");
            if (parent)
                result.ducts[*parent].children.push_back(result.ducts.size());
            pending.push_back({next, result.ducts.size()});
            result.ducts.push_back(std::move(info));
        }
    }
    if (used.size() != edges.size())
        throw std::invalid_argument("Multi-level network has disconnected ducts or risers");
    const auto equipment = [&](const auto &blocks, auto &output) {
        for (const auto &block : blocks) {
            std::optional<std::size_t> found;
            for (const auto port : equipment_ports.at(block.id)) {
                const auto at = incoming.find(port);
                if (at == incoming.end())
                    continue;
                const auto index = at->second;
                const auto &info = result.ducts[index];
                const auto *axis = std::get_if<HorizontalDuctAxis>(&info.axis);
                if (axis && axis->level_id == membership.at(block.id) &&
                    detail::distance(ports[port], block.raw_block.insertion) <= tolerance) {
                    if (found)
                        throw std::invalid_argument("Ambiguous equipment attachment");
                    found = index;
                }
            }
            if (!found)
                throw std::invalid_argument(block.id + ": equipment has no supplying duct");
            output.push_back({block, *found, result.ducts[*found].children.empty()});
        }
    };
    equipment(network.air_terminal_blocks_infos, result.air_terminals);
    equipment(network.damper_blocks_infos, result.dampers);
    return result;
}
} // namespace dsd::application
