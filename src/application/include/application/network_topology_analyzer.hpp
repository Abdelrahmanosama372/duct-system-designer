#pragma once
#include "application/duct_network.hpp"
#include <variant>

namespace dsd::application {
struct HorizontalDuctAxis {
    std::string level_id;
};

struct VerticalDuctAxis {
    std::string riser_id, upper_connection_id, lower_connection_id;
    double upper_floor_mm = 0, lower_floor_mm = 0;
};

using DuctAxis = std::variant<HorizontalDuctAxis, VerticalDuctAxis>;

struct DuctInfo {
    std::string id;
    int component_id;
    geometry::Line line; // Oriented inlet to outlet, snapped in XY.
    double flow;
    std::optional<double> width, height;
    std::optional<std::size_t> parent;
    std::vector<std::size_t> children;
    DuctAxis axis = HorizontalDuctAxis{};
    std::optional<double> cod_elevation = std::nullopt; // Resolved after sizing, independent of CAD Z.
};

struct EquipmentInfo {
    BlockInfo block;
    std::size_t upstream_duct;
    bool at_duct_end;
    std::optional<double> absolute_neck_elevation = std::nullopt;
};

namespace TopologyExclusionReasons {
inline constexpr char TerminalConnectedDanglingDuct[] = "TerminalConnectedDanglingDuct";
}

struct TopologyExclusion {
    std::string item_id, reason, terminal_id;
};

struct NetworkTopology {
    std::vector<DuctInfo> ducts; // Parent before child; the first duct is the root.
    std::vector<EquipmentInfo> air_terminals;
    std::vector<EquipmentInfo> dampers;
    std::vector<TopologyExclusion> exclusions; // Computed from connectivity; source candidates remain untouched.
};
// Draft editing follows each junction once so an unwanted loop-closing
// connection can be excluded. Analysis and generation keep strict rejection.
enum class TopologyLoopPolicy { Reject, StopAtVisitedJunction };

class TopologyAnalyzer {
public:
    [[nodiscard]] NetworkTopology analyze(const DuctNetwork &network,
                                          TopologyLoopPolicy loop_policy = TopologyLoopPolicy::Reject) const;
};
} // namespace dsd::application
