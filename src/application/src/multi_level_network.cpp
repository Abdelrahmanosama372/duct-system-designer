#include "application/multi_level_network.hpp"
#include "application/project_information.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

namespace dsd::application {
void capture_level_snapshots(MultiLevelDefinition& definition,
                             const std::vector<BuildingLevel>& project_levels) {
    validate_multi_level_definition(definition, project_levels);
    for (auto& level : definition.levels) {
        const auto source = std::find_if(project_levels.begin(), project_levels.end(),
            [&](const auto& candidate) { return candidate.id == level.level_id; });
        level.floor_elevation_mm = source->elevation_mm;
        level.boundary_handle = source->boundary_handle;
    }
}
void validate_multi_level_definition(const MultiLevelDefinition& definition,
                                     const std::vector<BuildingLevel>& project_levels) {
    validate_building_levels(project_levels);
    if (definition.levels.empty() || definition.risers.empty())
        throw std::invalid_argument("A multi-level definition requires levels and risers");
    std::map<std::string, const BuildingLevel*> available;
    for (const auto& level : project_levels)
        available.emplace(level.id, &level);
    std::set<std::string> levels, items, risers, connections, markers;
    for (const auto& level : definition.levels) {
        const auto found = available.find(level.level_id);
        if (found == available.end() || found->second->boundary_handle.empty())
            throw std::invalid_argument(
                "Participating levels require saved project levels and boundaries");
        if (!levels.insert(level.level_id).second)
            throw std::invalid_argument("Duplicate participating level");
        for (const auto& id : level.item_ids)
            if (id.empty() || !items.insert(id).second)
                throw std::invalid_argument("Each network item must belong to exactly one level");
    }
    for (const auto& riser : definition.risers) {
        if (riser.id.empty() || !risers.insert(riser.id).second)
            throw std::invalid_argument("Riser IDs must be nonempty and unique");
        if (riser.connections.size() < 2 || riser.spans.size() != riser.connections.size() - 1)
            throw std::invalid_argument(
                "A riser requires two or more connections and consecutive spans");
        std::set<std::string> connected_levels;
        std::vector<const RiserConnection*> ordered;
        for (const auto& connection : riser.connections) {
            if (connection.id.empty() || !connections.insert(connection.id).second)
                throw std::invalid_argument("Connection IDs must be nonempty and unique");
            if (!levels.contains(connection.level_id) ||
                !connected_levels.insert(connection.level_id).second)
                throw std::invalid_argument("A riser requires distinct participating levels");
            if (connection.source_handle.empty() ||
                !markers.insert(connection.source_handle).second)
                throw std::invalid_argument("Each connection requires its own source indicator");
            ordered.push_back(&connection);
        }
        const auto elevation = [&](const auto* connection) {
            return available.at(connection->level_id)->elevation_mm;
        };
        std::sort(ordered.begin(), ordered.end(),
                  [&](const auto* a, const auto* b) { return elevation(a) > elevation(b); });
        std::set<std::pair<std::string, std::string>> expected;
        for (std::size_t i = 1; i < ordered.size(); ++i) {
            if (elevation(ordered[i - 1]) <= elevation(ordered[i]))
                throw std::invalid_argument("Riser levels must have distinct elevations");
            expected.emplace(ordered[i - 1]->id, ordered[i]->id);
        }
        for (const auto& span : riser.spans) {
            if (span.id.empty() || !items.insert(span.id).second)
                throw std::invalid_argument("Riser span and plan item IDs must be unique");
            if (!expected.erase({span.upper_connection_id, span.lower_connection_id}))
                throw std::invalid_argument(
                    "Each span must join consecutive connections from upper to lower");
        }
    }
}
} // namespace dsd::application
