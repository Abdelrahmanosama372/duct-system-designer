#pragma once
#include "ductsystem/duct_system.hpp"
#include "pressureloss/pressure_loss_result.hpp"
#include <map>
#include <optional>

namespace dsd::pressureloss {
struct PressureLossTreeNode {
    ComponentPressureLoss loss;
    std::vector<std::size_t> children;
    std::optional<std::string> terminal_id;
};

struct PressureLossRoute {
    std::vector<std::size_t> node_indices;
    std::vector<int> component_ids; // A fitting may occur with different flow paths on different routes.
    std::string terminal_id;
    double pressure_loss_pa = 0;
};

class PressureLossTree {
public:
    static PressureLossTree build(std::shared_ptr<const ductsystem::DuctSystem> system,
                                  const std::map<int, std::vector<ComponentPressureLoss>> &losses,
                                  const std::map<int, std::string> &terminal_endpoints);

    const std::vector<PressureLossTreeNode> &nodes() const {
        return nodes_;
    }

    const ductsystem::DuctSystem &system() const {
        return *system_;
    }

    const ductsystem::SheetMetalComponent &component(int id) const;
    std::vector<PressureLossRoute> terminal_routes() const;
    PressureLossRoute maximum_pressure_route() const;

    double maximum_pressure_loss() const {
        return maximum_pressure_route().pressure_loss_pa;
    }

private:
    std::shared_ptr<const ductsystem::DuctSystem> system_;
    std::vector<PressureLossTreeNode> nodes_;
};
} // namespace dsd::pressureloss
