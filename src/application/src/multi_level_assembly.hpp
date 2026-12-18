#pragma once
#include "application/multi_level_model_inputs.hpp"

namespace dsd::application::detail {
struct MultiLevelAssembly {
    MultiLevelModelInputs inputs;
    NetworkModel model;
    std::optional<ductsystem::DuctSystemConfig> config;
    std::vector<std::shared_ptr<ductsystem::SheetMetalNode>> ducts;
    int next_id = 0;
};

MultiLevelAssembly assemble_multi_level_floors(const DuctNetwork &network,
                                               const ductsystem::FittingSizingConfig &fittings);
void connect_multi_level_risers(MultiLevelAssembly &assembly);
} // namespace dsd::application::detail
