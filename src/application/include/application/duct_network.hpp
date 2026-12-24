#pragma once

#include "application/multi_level_network.hpp"
#include "application/network_sizing_configuration.hpp"
#include "application/project_information.hpp"
#include "geometry/block.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dsd::application {

enum class NetworkSystemType { Supply, Return, Exhaust };
enum class NetworkFlowSource { AirTerminals, ManualDuctFlows };
enum class NetworkMaterial { GalvanizedSteel, StainlessSteel, Aluminum, CarbonSteel };
enum class NetworkItemType { Segment, AirTerminal, Damper };

struct SourcePath {
    std::string source_id; // CAD handle, not a generated DUCT ID
    std::wstring layer;
    std::vector<geometry::Point> vertices; // Only XY is used; processing returns Z = 0.
    bool closed = false;
    bool has_curves = false;
};

struct SourcePiece {
    std::string source_id;
    std::size_t vertex_index;
};

struct LineInfo {
    std::string id;
    geometry::Line raw_line;
    Metadata metadata;
    std::vector<SourcePiece> sources;
};

// Retained source spans keep excluded branches out when equipment changes segmentation.
struct ExcludedSourceSpan {
    geometry::Line raw_line;
    SourcePiece source;
};

struct BranchExclusionSummary {
    std::vector<std::string> duct_ids, air_terminal_ids, damper_ids;
};

struct BlockInfo {
    std::string id;
    geometry::Block raw_block;
    Metadata metadata;
};

struct VisualizationRectangle {
    std::string id;
    std::string item_id;
    NetworkItemType type;
    std::array<geometry::Point, 4> corners;
    Metadata metadata;
};

struct VisualizationTextFields {
    bool flow = false;
    bool dimensions = false;
    bool bod = false;
};

struct VisualizationText {
    std::string id;
    std::string item_id;
    NetworkItemType type;
    geometry::Point bottom_center;
    double rotation;
    double height_mm;
    std::vector<std::string> lines;
};

struct NetworkIdsTree {
    std::string root_id;
    // Every item occurs once; an empty parent denotes the root.
    std::map<std::string, std::optional<std::string>> parents;
};

struct NetworkProcessingOptions {
    double connection_tolerance_mm = 5;
    double angle_threshold_degrees = 5;
    double visualization_width_mm = 200;
    double visualization_end_inset_mm = 250;
    double block_visualization_offset_mm = 50;
    double visualization_text_height_mm = 35;
    double visualization_text_offset_mm = 50;
    double minimum_segment_length_mm = 100;
};

// The UI owns unregistered/editing copies; the application owns registered
// snapshots. Processing services return values without retaining drafts.
struct DuctNetwork {
    std::string id;
    std::wstring name;
    NetworkSystemType system_type = NetworkSystemType::Supply;
    NetworkFlowSource flow_source = NetworkFlowSource::AirTerminals;
    NetworkMaterial material = NetworkMaterial::GalvanizedSteel;
    NetworkSizingConfiguration sizing;
    std::string document_key;
    std::optional<SourcePath> root;
    std::vector<SourcePath> lines;
    std::vector<std::wstring> air_terminal_block_names;
    std::optional<std::wstring> damper_block_name;
    std::vector<LineInfo> segmented_lines_infos;
    std::vector<ExcludedSourceSpan> excluded_spans;
    std::vector<VisualizationRectangle> segmented_lines_vis_rectangles;
    std::vector<BlockInfo> air_terminal_blocks_infos;
    std::vector<VisualizationRectangle> air_terminals_blocks_vis_rectangles;
    std::vector<BlockInfo> damper_blocks_infos;
    std::vector<VisualizationRectangle> damper_blocks_vis_rectangles;
    NetworkIdsTree network_ids_tree;
    NetworkProcessingOptions options;
    short color_index = 11;
    std::optional<MultiLevelDefinition> multi_level = std::nullopt;
    // Saved floor reference; entered elevations remain relative to this floor.
    std::optional<BuildingLevel> single_level = std::nullopt;
    // Projected root pick in drawing XY millimetres; source geometry is unchanged.
    std::optional<geometry::Point> root_pick_point = std::nullopt;
};

inline bool matches_air_terminal(const DuctNetwork &network, const std::wstring &name) {
    const auto &names = network.air_terminal_block_names;
    return std::find(names.begin(), names.end(), name) != names.end();
}

inline constexpr std::array<short, 12> NetworkColorPool{11, 31, 51, 71, 91, 111, 131, 151, 171, 191, 211, 231};

std::string network_item_id(const std::string &prefix, std::size_t number);

} // namespace dsd::application
