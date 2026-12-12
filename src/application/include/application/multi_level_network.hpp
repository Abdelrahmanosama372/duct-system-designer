#pragma once
#include "application/network_metadata.hpp"
#include "geometry/primitives.hpp"
#include <array>
#include <optional>
#include <vector>

namespace dsd::application {
struct BuildingLevel;
struct LevelNetwork {
    std::string level_id;
    std::vector<std::string> item_ids; // References; DuctNetwork owns the actual items.
    std::vector<std::wstring> air_terminal_block_names;
    std::optional<std::wstring> damper_block_name;
    double floor_elevation_mm = 0; // Snapshot resolved from the saved project level.
    std::string boundary_handle = {}; // Required source at the time of analysis/registration.
};
struct RiserConnection {
    std::string id, level_id, source_handle;
    std::array<geometry::Point, 4> indicator_outline{}; // Drawing XY, not sized duct geometry.
};
struct RiserSpan {
    std::string id, upper_connection_id, lower_connection_id;
    Metadata inputs{{"flow", "0"}, {"width", "AC"}, {"height", "AC"}};
};
struct Riser {
    std::string id;
    std::vector<RiserConnection> connections;
    std::vector<RiserSpan> spans;
};
struct MultiLevelDefinition {
    std::vector<LevelNetwork> levels;
    std::vector<Riser> risers;
};
// Refresh only while preparing or re-analyzing a draft, never during recovery.
void capture_level_snapshots(MultiLevelDefinition& definition,
                             const std::vector<BuildingLevel>& project_levels);
// Validates a completed definition's references and ownership. Mutable drafts may
// remain incomplete; drawing geometry, attachment, flow and root checks come later.
void validate_multi_level_definition(const MultiLevelDefinition& definition,
                                     const std::vector<BuildingLevel>& project_levels);
} // namespace dsd::application
