#include "application/multi_level_processor.hpp"
#include "application/network_discovery.hpp"
#include "application/network_input_resolver.hpp"
#include "application/network_segmentor.hpp"
#include "application/network_topology_analyzer.hpp"
#include "application/riser_symbol_factory.hpp"
#include "application/visualization_rectangle_factory.hpp"
#include "network_equipment.hpp"
#include "network_topology_exclusions.hpp"
#include <set>

namespace dsd::application {
DuctNetwork MultiLevelNetworkProcessor::prepare(DuctNetwork draft, const std::vector<geometry::Block> &blocks,
                                                const std::vector<LevelBoundary> &boundaries) const {
    if (!draft.multi_level || !draft.root || draft.root->vertices.empty())
        throw std::invalid_argument("A multi-level draft requires a root");
    draft.single_level.reset();
    const double tolerance = draft.options.connection_tolerance_mm;
    const auto root_level = find_level(boundaries, draft.root->vertices.front(), tolerance).level.id;
    const auto candidates = draft.lines;
    const auto previous = draft;
    draft.lines.clear();
    draft.segmented_lines_infos.clear();
    draft.air_terminal_blocks_infos.clear();
    draft.damper_blocks_infos.clear();
    draft.segmented_lines_vis_rectangles.clear();
    draft.air_terminals_blocks_vis_rectangles.clear();
    draft.damper_blocks_vis_rectangles.clear();
    draft.network_ids_tree = {};
    auto &definition = *draft.multi_level;
    const auto add_level = [&](const std::string &id) {
        if (std::none_of(definition.levels.begin(), definition.levels.end(),
                         [&](const auto &l) { return l.level_id == id; }))
            definition.levels.push_back({id, {}, {}, {}});
    };
    add_level(root_level);
    for (const auto &riser : definition.risers)
        for (const auto &connection : riser.connections)
            add_level(connection.level_id);
    std::map<std::string, std::string> source_levels;
    for (auto &level : definition.levels) {
        const auto found = std::find_if(boundaries.begin(), boundaries.end(),
                                        [&](const auto &b) { return b.level.id == level.level_id; });
        if (found == boundaries.end())
            throw std::invalid_argument("Participating level boundary is missing");
        level.floor_elevation_mm = found->level.elevation_mm;
        level.boundary_handle = found->level.boundary_handle;
        level.item_ids.clear();
        DuctNetwork local = draft;
        local.multi_level.reset();
        local.single_level.reset();
        local.lines.clear();
        local.air_terminal_block_names = level.air_terminal_block_names;
        local.damper_block_name = level.damper_block_name;
        if (local.damper_block_name &&
            std::find(local.air_terminal_block_names.begin(), local.air_terminal_block_names.end(),
                      *local.damper_block_name) != local.air_terminal_block_names.end())
            throw std::invalid_argument("Terminal and damper block names must differ");
        std::vector<SourcePath> paths, seeds;
        for (const auto &path : candidates) {
            if (path.vertices.empty())
                continue;
            bool indicator = false;
            for (const auto &riser : definition.risers)
                for (const auto &connection : riser.connections)
                    indicator |= is_indicator_stroke(path, connection, tolerance);
            if (!indicator)
                paths.push_back(path);
        }
        if (level.level_id == root_level)
            seeds.push_back(*draft.root);
        for (const auto &riser : definition.risers) {
            for (const auto &connection : riser.connections) {
                if (connection.level_id != level.level_id)
                    continue;
                std::vector<SourcePath> attached;
                for (const auto &path : paths) {
                    for (const auto endpoint : {path.vertices.front(), path.vertices.back()}) {
                        bool touches = false;
                        for (std::size_t i = 0; i < 4; ++i) {
                            const auto a = connection.indicator_outline[i],
                                       b = connection.indicator_outline[(i + 1) % 4];
                            touches |=
                                std::hypot(endpoint.x - (a.x + b.x) / 2, endpoint.y - (a.y + b.y) / 2) <= tolerance;
                        }
                        if (touches)
                            attached.push_back(path);
                    }
                }
                if (attached.size() != 1)
                    throw std::invalid_argument(
                        connection.id + ": select an indicator with exactly one duct endpoint at an edge midpoint");
                seeds.push_back(attached.front());
            }
        }
        std::set<std::string> included;
        for (const auto &seed : seeds)
            for (const auto &line : discovery_.discover(seed, paths, draft.options))
                if (included.insert(line.source_id).second) {
                    const auto [owner, inserted] = source_levels.emplace(line.source_id, level.level_id);
                    if (!inserted && owner->second != level.level_id)
                        throw std::invalid_argument("One source path is connected to different floor networks");
                    local.lines.push_back(line);
                }
        if (local.lines.empty())
            continue;
        // A boundary identifies a floor's seeds, without clipping their connected network.
        const auto &local_blocks = blocks;
        local.air_terminal_blocks_infos = previous.air_terminal_blocks_infos;
        local.air_terminal_blocks_infos.insert(local.air_terminal_blocks_infos.end(),
                                               draft.air_terminal_blocks_infos.begin(),
                                               draft.air_terminal_blocks_infos.end());
        local.damper_blocks_infos = previous.damper_blocks_infos;
        local.damper_blocks_infos.insert(local.damper_blocks_infos.end(), draft.damper_blocks_infos.begin(),
                                         draft.damper_blocks_infos.end());
        auto equipment = detail::match_equipment(local, local_blocks);
        auto old = previous.segmented_lines_infos;
        old.insert(old.end(), draft.segmented_lines_infos.begin(), draft.segmented_lines_infos.end());
        for (const auto &riser : definition.risers)
            for (const auto &span : riser.spans)
                old.push_back({span.id, {{0, 0}, {0, 0}}, {}, {}});
        auto segments = segmentor_.segment(local.lines, equipment.split_points, draft.options, old,
                                           draft.excluded_spans, !equipment.air_terminals.empty());
        const auto detached = [&](const auto &block) {
            return std::none_of(segments.begin(), segments.end(), [&](const auto &segment) {
                const auto p = block.raw_block.insertion;
                const auto a = segment.raw_line.start, b = segment.raw_line.end;
                return std::hypot(p.x - a.x, p.y - a.y) <= tolerance || std::hypot(p.x - b.x, p.y - b.y) <= tolerance;
            });
        };
        std::erase_if(equipment.air_terminals, detached);
        std::erase_if(equipment.dampers, detached);
        for (const auto &s : segments)
            level.item_ids.push_back(s.id);
        for (const auto &b : equipment.air_terminals)
            level.item_ids.push_back(b.id);
        for (const auto &b : equipment.dampers)
            level.item_ids.push_back(b.id);
        draft.lines.insert(draft.lines.end(), local.lines.begin(), local.lines.end());
        draft.segmented_lines_infos.insert(draft.segmented_lines_infos.end(), segments.begin(), segments.end());
        draft.air_terminal_blocks_infos.insert(draft.air_terminal_blocks_infos.end(), equipment.air_terminals.begin(),
                                               equipment.air_terminals.end());
        draft.damper_blocks_infos.insert(draft.damper_blocks_infos.end(), equipment.dampers.begin(),
                                         equipment.dampers.end());
    }
    for (auto &riser : definition.risers) {
        std::sort(riser.connections.begin(), riser.connections.end(), [&](const auto &a, const auto &b) {
            const auto elevation = [&](const auto &c) {
                return std::find_if(definition.levels.begin(), definition.levels.end(),
                                    [&](const auto &l) { return l.level_id == c.level_id; })
                    ->floor_elevation_mm;
            };
            return elevation(a) > elevation(b);
        });
        const auto old = riser.spans;
        riser.spans.clear();
        std::set<std::string> ids;
        for (const auto &s : draft.segmented_lines_infos)
            ids.insert(s.id);
        for (const auto &r : definition.risers)
            for (const auto &s : r.spans)
                ids.insert(s.id);
        for (const auto &r : previous.multi_level->risers)
            for (const auto &s : r.spans)
                ids.insert(s.id);
        std::size_t number = 1;
        for (std::size_t i = 1; i < riser.connections.size(); ++i) {
            const auto &upper = riser.connections[i - 1].id;
            const auto &lower = riser.connections[i].id;
            const auto found = std::find_if(old.begin(), old.end(), [&](const auto &s) {
                return s.upper_connection_id == upper && s.lower_connection_id == lower;
            });
            if (found != old.end())
                riser.spans.push_back(*found);
            else {
                while (ids.contains(network_item_id("DUCT", number)))
                    ++number;
                auto id = network_item_id("DUCT", number++);
                ids.insert(id);
                riser.spans.push_back({id, upper, lower});
            }
        }
    }
    for (const auto &s : draft.segmented_lines_infos) {
        draft.segmented_lines_vis_rectangles.push_back(visuals_.create_for_segment(draft.id, s, draft.options));
        if (std::any_of(s.sources.begin(), s.sources.end(),
                        [&](const auto &p) { return p.source_id == draft.root->source_id; }))
            if (draft.network_ids_tree.root_id.empty())
                draft.network_ids_tree.root_id = s.id;
    }
    for (const auto &riser : definition.risers)
        for (const auto &connection : riser.connections)
            if (const auto *span = connection_span(riser, connection.id))
                draft.segmented_lines_vis_rectangles.push_back(RiserSymbolFactory{}.visualization(
                    draft.id, connection, *span, positive_metadata_value(span->inputs, "width").value_or(200),
                    positive_metadata_value(span->inputs, "height").value_or(200)));
    for (const auto &b : draft.air_terminal_blocks_infos)
        draft.air_terminals_blocks_vis_rectangles.push_back(
            visuals_.create_for_block(draft.id, b, NetworkItemType::AirTerminal, draft.options));
    for (const auto &b : draft.damper_blocks_infos)
        draft.damper_blocks_vis_rectangles.push_back(
            visuals_.create_for_block(draft.id, b, NetworkItemType::Damper, draft.options));
    try {
        const auto topology = TopologyAnalyzer{}.analyze(draft, TopologyLoopPolicy::StopAtVisitedJunction);
        std::erase_if(draft.segmented_lines_vis_rectangles, [&](const auto &visual) {
            return std::any_of(topology.exclusions.begin(), topology.exclusions.end(),
                               [&](const auto &item) { return item.item_id == visual.item_id; });
        });
        draft.network_ids_tree.root_id = topology.ducts.front().id;
        for (const auto &duct : topology.ducts)
            draft.network_ids_tree.parents[duct.id] =
                duct.parent ? std::optional{topology.ducts[*duct.parent].id} : std::nullopt;
        for (const auto &b : topology.air_terminals)
            draft.network_ids_tree.parents[b.block.id] = topology.ducts[b.upstream_duct].id;
        for (const auto &b : topology.dampers)
            draft.network_ids_tree.parents[b.block.id] = topology.ducts[b.upstream_duct].id;
    } catch (const std::exception &) { /* Incomplete selection remains an editable draft. */
        if (detail::has_short_segments(draft))
            throw;
    }
    return draft;
}
} // namespace dsd::application
