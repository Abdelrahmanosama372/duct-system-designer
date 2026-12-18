#pragma once
#include "application/network_model.hpp"

namespace dsd::application {
struct LevelPlacement {
    geometry::Point3D translation;
};

struct MultiLevelModelInputs {
    DuctNetwork network; // Resolved values belong to this model snapshot only.
    NetworkTopology topology;
    std::map<std::string, LevelPlacement> levels;
    std::map<std::string, std::size_t> connection_ducts;
    std::map<std::string, geometry::Point> connection_centers;
};

MultiLevelModelInputs resolve_multi_level_model_inputs(const DuctNetwork &network);
} // namespace dsd::application
