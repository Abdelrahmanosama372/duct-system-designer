#include "application/network_persistence.hpp"
#include <algorithm>
#include <set>

namespace dsd::application::persistence {
RecoveryPlan NetworkRecoveryService::plan(const NetworkRecord &record,
                                          const std::function<bool(const std::string &, bool)> &source_exists,
                                          const std::function<bool(const EntityDefinition &)> &output_exists,
                                          const std::vector<BuildingLevel> &project_levels) const {
    RecoveryPlan result;
    std::set<std::pair<std::string, bool>> sources;
    const auto &network = record.registered.network;
    if (network.root)
        sources.emplace(network.root->source_id, false);
    for (const auto &line : network.lines)
        sources.emplace(line.source_id, false);
    for (const auto &segment : network.segmented_lines_infos)
        for (const auto &source : segment.sources)
            sources.emplace(source.source_id, false);
    for (const auto &block : network.air_terminal_blocks_infos)
        sources.emplace(block.raw_block.source_id, true);
    for (const auto &block : network.damper_blocks_infos)
        sources.emplace(block.raw_block.source_id, true);
    if (network.single_level) {
        const auto &level = *network.single_level;
        const auto current = std::find_if(project_levels.begin(), project_levels.end(),
                                          [&](const auto &candidate) { return candidate.id == level.id; });
        if (current == project_levels.end() || current->boundary_handle.empty())
            result.missing_sources.push_back("level:" + level.id);
        sources.emplace(level.boundary_handle, false);
    }
    if (network.multi_level) {
        for (const auto &level : network.multi_level->levels) {
            const auto current = std::find_if(project_levels.begin(), project_levels.end(),
                                              [&](const auto &candidate) { return candidate.id == level.level_id; });
            if (current == project_levels.end() || current->boundary_handle.empty())
                result.missing_sources.push_back("level:" + level.level_id);
            sources.emplace(level.boundary_handle, false);
        }
        for (const auto &riser : network.multi_level->risers)
            for (const auto &connection : riser.connections)
                sources.emplace(connection.source_handle, false);
    }
    if (!network.root)
        result.missing_sources.push_back("<root>");
    for (const auto &[handle, block] : sources)
        if (handle.empty() || !source_exists(handle, block))
            result.missing_sources.push_back(handle);
    if (!result.consistent())
        return result;
    for (std::size_t i = 0; i < record.entities.size(); ++i)
        if (!output_exists(record.entities[i]))
            result.missing_entities.push_back(i);
    return result;
}
} // namespace dsd::application::persistence
