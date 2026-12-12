#include "application/network_selection.hpp"
#include <set>
#include <stdexcept>
namespace dsd::application {
NetworkSelectionGroup select_visualizations_on_level(const DuctNetwork &network,
                                                     const std::string &anchor_id) {
    const VisualizationRectangle *anchor = nullptr;
    const std::vector<VisualizationRectangle> *rectangles = nullptr;
    for (const auto *candidates :
         {&network.segmented_lines_vis_rectangles, &network.air_terminals_blocks_vis_rectangles}) {
        const auto found =
            std::find_if(candidates->begin(), candidates->end(),
                         [&](const auto &rectangle) { return rectangle.id == anchor_id; });
        if (found != candidates->end()) {
            anchor = &*found;
            rectangles = candidates;
            break;
        }
    }
    if (!anchor)
        throw std::invalid_argument("Select a current duct or air-terminal visualization");
    std::set<std::string> supported_ids;
    if (anchor->type == NetworkItemType::Segment)
        for (const auto &segment : network.segmented_lines_infos)
            supported_ids.insert(segment.id);
    else if (anchor->type == NetworkItemType::AirTerminal)
        for (const auto &block : network.air_terminal_blocks_infos)
            supported_ids.insert(block.id);
    const auto supported_item = [&](const auto &rectangle) {
        return rectangle.type == anchor->type && supported_ids.contains(rectangle.item_id);
    };
    if (!supported_item(*anchor))
        throw std::invalid_argument("Select a horizontal duct or air terminal");
    std::map<std::string, std::string> levels;
    if (network.multi_level) {
        for (const auto &level : network.multi_level->levels)
            for (const auto &id : level.item_ids)
                if (!levels.emplace(id, level.level_id).second)
                    throw std::invalid_argument("An item belongs to more than one level");
        if (!levels.contains(anchor->item_id))
            throw std::invalid_argument("Selected item has no level information");
    }
    NetworkSelectionGroup result{anchor->type, {}, {}};
    std::set<std::string> visual_ids, item_ids;
    const auto append = [&](const auto &rectangle) {
        if (rectangle.type != anchor->type || !supported_item(rectangle))
            return;
        if (network.multi_level && (!levels.contains(rectangle.item_id) ||
                                    levels.at(rectangle.item_id) != levels.at(anchor->item_id)))
            return;
        if (visual_ids.insert(rectangle.id).second)
            result.visualization_ids.push_back(rectangle.id);
        if (item_ids.insert(rectangle.item_id).second)
            result.item_ids.push_back(rectangle.item_id);
    };
    append(*anchor);
    for (const auto &rectangle : *rectangles)
        append(rectangle);
    return result;
}
} // namespace dsd::application
