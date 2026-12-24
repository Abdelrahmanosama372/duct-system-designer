#include "network_branch_exclusion.hpp"
#include "application/application.hpp"
#include "application/multi_level_drawing.hpp"
#include "application/network_segmentor.hpp"
#include "application/visualization_rectangle_factory.hpp"
#include "network_geometry.hpp"
#include "network_topology.hpp"
#include <set>

namespace dsd::application {
BranchExclusionSummary DsdApplication::describe_network_branch(const DuctNetwork &network,
                                                               const std::string &segment_id) const {
    // Use physical parent/child relationships, not the visualization ID tree's
    // arbitrary ordering of siblings sharing a junction.
    const auto topology = TopologyAnalyzer{}.analyze(network, TopologyLoopPolicy::StopAtVisitedJunction);
    const auto selected = std::find_if(topology.ducts.begin(), topology.ducts.end(),
                                       [&](const auto &duct) { return duct.id == segment_id; });
    if (selected == topology.ducts.end())
        throw std::invalid_argument("Select a current duct visualization");
    if (!selected->parent)
        throw std::invalid_argument("The root duct cannot be excluded");
    std::vector<std::size_t> pending{static_cast<std::size_t>(selected - topology.ducts.begin())};
    std::set<std::size_t> removed;
    BranchExclusionSummary result;
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const auto index = pending[i];
        if (!removed.insert(index).second)
            continue;
        const auto &duct = topology.ducts[index];
        result.duct_ids.push_back(duct.id);
        pending.insert(pending.end(), duct.children.begin(), duct.children.end());
    }
    for (const auto &item : topology.air_terminals)
        if (removed.contains(item.upstream_duct))
            result.air_terminal_ids.push_back(item.block.id);
    for (const auto &item : topology.dampers)
        if (removed.contains(item.upstream_duct))
            result.damper_ids.push_back(item.block.id);
    return result;
}

DuctNetwork DsdApplication::exclude_network_branch(DuctNetwork network, const std::string &segment_id) const {
    const auto branch = describe_network_branch(network, segment_id);
    std::set<std::string> ducts(branch.duct_ids.begin(), branch.duct_ids.end());
    const std::set<std::string> terminals(branch.air_terminal_ids.begin(), branch.air_terminal_ids.end());
    const std::set<std::string> dampers(branch.damper_ids.begin(), branch.damper_ids.end());
    // A manually removed terminal's source tail must not survive as an orphan.
    // Keep the existing source-span exclusion path and user-facing branch summary.
    for (const auto &item : TopologyAnalyzer{}.analyze(network, TopologyLoopPolicy::StopAtVisitedJunction).exclusions)
        if (terminals.contains(item.terminal_id))
            ducts.insert(item.item_id);
    if (network.multi_level) {
        for (const auto &riser : network.multi_level->risers)
            for (const auto &connection : riser.connections) {
                const auto &levels = network.multi_level->levels;
                const auto &level = *std::find_if(levels.begin(), levels.end(),
                                                  [&](const auto &l) { return l.level_id == connection.level_id; });
                std::vector<LineInfo> local;
                for (const auto &segment : network.segmented_lines_infos)
                    if (std::find(level.item_ids.begin(), level.item_ids.end(), segment.id) != level.item_ids.end())
                        local.push_back(segment);
                if (ducts.contains(
                        connection_attachment(connection, local, network.options.connection_tolerance_mm).first))
                    throw std::invalid_argument("Use the riser controls to remove paths containing riser connections");
            }
    }
    const auto edges = detail::edges(network.lines);
    for (const auto &segment : network.segmented_lines_infos)
        if (ducts.contains(segment.id)) {
            const auto before = network.excluded_spans.size();
            const auto a = segment.raw_line.start, b = segment.raw_line.end;
            const double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
            // Store actual source-edge intervals, even when the segment approximates
            // a polyline containing several turns below the angle threshold.
            for (const auto &edge : edges) {
                if (std::none_of(segment.sources.begin(), segment.sources.end(), [&](const auto &source) {
                        return source.source_id == edge.source.source_id &&
                               source.vertex_index == edge.source.vertex_index;
                    }))
                    continue;
                const auto along = [&](const auto &p) { return ((p.x - a.x) * dx + (p.y - a.y) * dy) / length2; };
                const double start = along(edge.a), end = along(edge.b), delta = end - start;
                if (std::abs(delta) < detail::epsilon)
                    continue;
                const double first = std::max(0., std::min(-start / delta, (1 - start) / delta));
                const double last = std::min(1., std::max(-start / delta, (1 - start) / delta));
                if (last - first > detail::epsilon)
                    network.excluded_spans.push_back(
                        {{detail::point_at(edge, first), detail::point_at(edge, last)}, edge.source});
            }
            if (network.excluded_spans.size() == before)
                throw std::invalid_argument("Cannot exclude a duct without its original source geometry");
        }
    std::erase_if(network.segmented_lines_infos, [&](const auto &item) { return ducts.contains(item.id); });
    std::erase_if(network.air_terminal_blocks_infos, [&](const auto &item) { return terminals.contains(item.id); });
    std::erase_if(network.damper_blocks_infos, [&](const auto &item) { return dampers.contains(item.id); });
    std::erase_if(network.segmented_lines_vis_rectangles,
                  [&](const auto &item) { return ducts.contains(item.item_id); });
    std::erase_if(network.air_terminals_blocks_vis_rectangles,
                  [&](const auto &item) { return terminals.contains(item.item_id); });
    std::erase_if(network.damper_blocks_vis_rectangles,
                  [&](const auto &item) { return dampers.contains(item.item_id); });
    detail::prune_network_sources(network);
    // Re-chain retained sources after obsolete junctions disappear. Equipment,
    // riser attachments and input transitions remain segmentation boundaries.
    const auto previous = network.segmented_lines_infos;
    std::vector<geometry::Point> protected_points;
    for (const auto &block : network.air_terminal_blocks_infos)
        protected_points.push_back(block.raw_block.insertion);
    for (const auto &block : network.damper_blocks_infos)
        protected_points.push_back(block.raw_block.insertion);
    if (network.multi_level) {
        network.segmented_lines_infos.clear();
        for (auto &level : network.multi_level->levels) {
            std::vector<LineInfo> local;
            std::set<std::string> sources;
            for (const auto &segment : previous)
                if (std::find(level.item_ids.begin(), level.item_ids.end(), segment.id) != level.item_ids.end()) {
                    local.push_back(segment);
                    for (const auto &source : segment.sources)
                        sources.insert(source.source_id);
                }
            auto points = protected_points;
            for (const auto &riser : network.multi_level->risers)
                for (const auto &connection : riser.connections)
                    if (connection.level_id == level.level_id) {
                        const auto attachment =
                            connection_attachment(connection, local, network.options.connection_tolerance_mm);
                        points.push_back(attachment.second);
                    }
            std::vector<SourcePath> paths;
            for (const auto &path : network.lines)
                if (sources.contains(path.source_id))
                    paths.push_back(path);
            auto segments = NetworkSegmentor{}.segment(paths, points, network.options, local, network.excluded_spans,
                                                       !network.air_terminal_blocks_infos.empty());
            std::erase_if(level.item_ids, [&](const auto &id) {
                return std::any_of(local.begin(), local.end(), [&](const auto &segment) { return segment.id == id; });
            });
            for (const auto &segment : segments)
                level.item_ids.push_back(segment.id);
            network.segmented_lines_infos.insert(network.segmented_lines_infos.end(), segments.begin(), segments.end());
        }
    } else {
        network.segmented_lines_infos =
            NetworkSegmentor{}.segment(network.lines, protected_points, network.options, previous,
                                       network.excluded_spans, !network.air_terminal_blocks_infos.empty());
    }
    std::erase_if(network.segmented_lines_vis_rectangles, [&](const auto &visual) {
        return std::any_of(previous.begin(), previous.end(),
                           [&](const auto &segment) { return segment.id == visual.item_id; });
    });
    for (const auto &segment : network.segmented_lines_infos)
        network.segmented_lines_vis_rectangles.push_back(
            VisualizationRectangleFactory{}.create_for_segment(network.id, segment, network.options));
    const auto topology = TopologyAnalyzer{}.analyze(network, TopologyLoopPolicy::StopAtVisitedJunction);
    std::erase_if(network.segmented_lines_vis_rectangles, [&](const auto &visual) {
        return std::any_of(topology.exclusions.begin(), topology.exclusions.end(),
                           [&](const auto &item) { return item.item_id == visual.item_id; });
    });
    if (network.multi_level) {
        for (auto &level : network.multi_level->levels)
            std::erase_if(level.item_ids, [&](const auto &id) {
                return ducts.contains(id) || terminals.contains(id) || dampers.contains(id);
            });
        network.network_ids_tree = {topology.ducts.front().id, {}};
        for (const auto &duct : topology.ducts)
            network.network_ids_tree.parents[duct.id] =
                duct.parent ? std::optional{topology.ducts[*duct.parent].id} : std::nullopt;
        for (const auto &terminal : topology.air_terminals)
            network.network_ids_tree.parents[terminal.block.id] = topology.ducts[terminal.upstream_duct].id;
        for (const auto &damper : topology.dampers)
            network.network_ids_tree.parents[damper.block.id] = topology.ducts[damper.upstream_duct].id;
    } else {
        auto active = network;
        if (network.root_pick_point)
            active.network_ids_tree.root_id = topology.ducts.front().id;
        std::erase_if(active.segmented_lines_infos, [&](const auto &segment) {
            return std::any_of(topology.exclusions.begin(), topology.exclusions.end(),
                               [&](const auto &item) { return item.item_id == segment.id; });
        });
        network.network_ids_tree = detail::build_network_ids_tree(active);
    }
    return network;
}

namespace detail {
void prune_network_sources(DuctNetwork &network) {
    std::set<std::string> used;
    for (const auto &segment : network.segmented_lines_infos)
        for (const auto &source : segment.sources)
            used.insert(source.source_id);
    std::erase_if(network.lines, [&](const auto &line) { return !used.contains(line.source_id); });
}

void prune_excluded_equipment(DuctNetwork &network) {
    if (network.excluded_spans.empty())
        return;
    const double tolerance = network.options.connection_tolerance_mm;
    const auto disconnected = [&](const auto &block) {
        return std::none_of(network.segmented_lines_infos.begin(), network.segmented_lines_infos.end(),
                            [&](const auto &segment) {
                                return distance(block.raw_block.insertion, segment.raw_line.start) <= tolerance ||
                                       distance(block.raw_block.insertion, segment.raw_line.end) <= tolerance;
                            });
    };
    std::erase_if(network.air_terminal_blocks_infos, disconnected);
    std::erase_if(network.damper_blocks_infos, disconnected);
    prune_network_sources(network);
}
} // namespace detail
} // namespace dsd::application
