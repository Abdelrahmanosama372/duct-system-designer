#pragma once
#include "pressureloss/pressure_loss_tables_manager.hpp"
#include "pressureloss/pressure_loss_tree.hpp"
#include <cstdint>

namespace dsd::application {
struct NetworkModel;
[[nodiscard]] std::map<int, std::string> network_route_endpoints(const NetworkModel &model);

struct NetworkPressureLossResult {
    std::string network_id;
    std::uint64_t source_revision, model_revision;
    pressureloss::PressureLossTree tree;
};
} // namespace dsd::application
