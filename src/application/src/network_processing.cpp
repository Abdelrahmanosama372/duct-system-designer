#include "application/application.hpp"
#include "application/multi_level_processor.hpp"
#include "network_branch_exclusion.hpp"
#include "network_equipment.hpp"
#include "network_topology.hpp"
#include "network_topology_exclusions.hpp"
#include <algorithm>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>

namespace dsd::application {

std::string network_item_id(const std::string &prefix, std::size_t number) {
    std::ostringstream value;
    value << prefix << '-' << std::setfill('0') << std::setw(3) << number;
    return value.str();
}

std::vector<SourcePath> DsdApplication::discover_connected_lines(const SourcePath &root,
                                                                 const std::vector<SourcePath> &candidates,
                                                                 const NetworkProcessingOptions &options) const {
    return network_discovery_.discover(root, candidates, options);
}

std::vector<VisualizationText> DsdApplication::create_visualization_texts(const DuctNetwork &network,
                                                                          const VisualizationTextFields &fields) const {
    return visualization_text_factory_.create(network, fields);
}

DuctNetwork DsdApplication::prepare_network(DuctNetwork draft, const std::vector<geometry::Block> &blocks,
                                            const std::vector<LevelBoundary> &boundaries) const {
    if (draft.multi_level)
        return MultiLevelNetworkProcessor{network_discovery_, network_segmentor_, visualization_rectangle_factory_}
            .prepare(std::move(draft), blocks, boundaries);
    if (!draft.root || draft.id.empty())
        throw std::invalid_argument("Network requires an ID and root");
    auto &names = draft.air_terminal_block_names;
    if (std::find(names.begin(), names.end(), std::wstring{}) != names.end())
        throw std::invalid_argument("An air terminal block type has no name");
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    if (draft.damper_block_name && std::find(names.begin(), names.end(), *draft.damper_block_name) != names.end())
        throw std::invalid_argument("Air terminal and damper templates must have different original names");
    draft.lines = network_discovery_.discover(*draft.root, draft.lines, draft.options);
    // Discovery returns the root first, projected into the drawing's XY plane.
    draft.root = draft.lines.front();
    auto equipment = detail::match_equipment(draft, blocks);
    draft.segmented_lines_infos =
        network_segmentor_.segment(draft.lines, equipment.split_points, draft.options, draft.segmented_lines_infos,
                                   draft.excluded_spans, !equipment.air_terminals.empty());
    draft.air_terminal_blocks_infos = std::move(equipment.air_terminals);
    draft.damper_blocks_infos = std::move(equipment.dampers);
    detail::prune_excluded_equipment(draft);
    std::set<std::string> excluded;
    std::optional<std::string> picked_inlet_id;
    if (!draft.air_terminal_blocks_infos.empty() || draft.root_pick_point) {
        try {
            const auto topology = TopologyAnalyzer{}.analyze(draft, TopologyLoopPolicy::StopAtVisitedJunction);
            if (draft.root_pick_point)
                picked_inlet_id = topology.ducts.front().id;
            for (const auto &item : topology.exclusions)
                excluded.insert(item.item_id);
        } catch (const std::invalid_argument &) {
            // Incomplete/looped drafts remain editable. Short retained ducts must
            // still fail the same input gate as before length validation was deferred.
            if (detail::has_short_segments(draft))
                throw;
        }
    }
    auto active = draft;
    if (picked_inlet_id)
        active.network_ids_tree.root_id = *picked_inlet_id;
    std::erase_if(active.segmented_lines_infos, [&](const auto &segment) { return excluded.contains(segment.id); });
    draft.network_ids_tree = detail::build_network_ids_tree(active);

    draft.single_level.reset();
    // Every retained segment must belong to the same floor. A network entirely
    // outside saved boundaries keeps the zero datum.
    bool unassigned = false;
    for (const auto &segment : draft.segmented_lines_infos) {
        if (excluded.contains(segment.id))
            continue;
        for (auto point : {segment.raw_line.start, segment.raw_line.end}) {
            const LevelBoundary *match = nullptr;
            for (const auto &boundary : boundaries) {
                if (!contains_xy(boundary, point, draft.options.connection_tolerance_mm))
                    continue;
                if (match)
                    throw std::invalid_argument("Network belongs to overlapping building levels");
                match = &boundary;
            }
            if (!match) {
                unassigned = true;
                continue;
            }
            if (draft.single_level && draft.single_level->id != match->level.id)
                throw std::invalid_argument("Single-level network crosses building levels");
            draft.single_level = match->level;
        }
    }
    if (draft.single_level && unassigned)
        throw std::invalid_argument("Single-level network extends outside its building level");

    draft.segmented_lines_vis_rectangles.clear();
    draft.air_terminals_blocks_vis_rectangles.clear();
    draft.damper_blocks_vis_rectangles.clear();
    for (const auto &segment : draft.segmented_lines_infos)
        if (!excluded.contains(segment.id))
            draft.segmented_lines_vis_rectangles.push_back(
                visualization_rectangle_factory_.create_for_segment(draft.id, segment, draft.options));
    for (const auto &terminal : draft.air_terminal_blocks_infos)
        draft.air_terminals_blocks_vis_rectangles.push_back(visualization_rectangle_factory_.create_for_block(
            draft.id, terminal, NetworkItemType::AirTerminal, draft.options));
    for (const auto &damper : draft.damper_blocks_infos)
        draft.damper_blocks_vis_rectangles.push_back(visualization_rectangle_factory_.create_for_block(
            draft.id, damper, NetworkItemType::Damper, draft.options));
    return draft;
}
} // namespace dsd::application
