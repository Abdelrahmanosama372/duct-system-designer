#include "ductsystem/visitors/pressure_loss_calculator.hpp"
#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
namespace dsd::ductsystem {
PressureLossCalculatorVisitor::PressureLossCalculatorVisitor(
    const DuctSystem &system, const pressureloss::PressureLossTablesManager &tables,
    pressureloss::AirProperties air, pressureloss::PressureLossTableOverrides overrides)
    : context_{system, tables, air, std::move(overrides)} {
    air.validate();
}
void PressureLossCalculatorVisitor::calculate() {
    if (context_.system.config().system_type != SystemType::Supply)
        throw std::invalid_argument("Pressure-loss calculation supports supply systems only");
    nodes_.clear();
    zero_.clear();
    results_.clear();
    for (const auto *node : context_.system.preorder_traversal()) {
        const auto &c = node->component();
        nodes_.emplace(c.id, node);
        if (!std::isfinite(c.flow) || c.flow < 0)
            throw std::invalid_argument("Invalid airflow for component " + std::to_string(c.id));
        const auto parent = node->parent().lock();
        if (c.flow == 0 || (parent && zero_.contains(parent->component().id)))
            zero_.insert(c.id);
    }
    try {
        for (const auto *node : context_.system.preorder_traversal())
            node->component().accept(*this);
    } catch (...) {
        results_.clear();
        throw;
    }
}
void PressureLossCalculatorVisitor::delegate(
    int id, const pressureloss::PressureLossCalculationStrategy &strategy,
    pressureloss::FlowPath path) {
    const auto found = nodes_.find(id);
    if (found == nodes_.end())
        throw std::invalid_argument("Call calculate before visiting pressure-loss components");
    const auto parent = found->second->parent().lock();
    const bool inherited_zero = parent && zero_.contains(parent->component().id);
    // A zero-demand branch does not suppress the independent, flowing main path.
    const bool zero_branch_with_live_main =
        path == pressureloss::FlowPath::Branch && !inherited_zero;
    if (zero_.contains(id) && !zero_branch_with_live_main) {
        pressureloss::ComponentPressureLoss loss;
        loss.component_id = id;
        loss.flow_path = path;
        loss.air_density_kg_m3 = context_.air.density_kg_m3;
        results_[id] = {loss};
        return;
    }
    try {
        results_[id] = strategy.calculate(*found->second, context_);
    } catch (const std::exception &error) {
        throw std::invalid_argument("Component " + std::to_string(id) + ": " + error.what());
    }
}

void PressureLossCalculatorVisitor::visit_rectangular_damper(const RectangularDamper &c) {
    // Damper resistance is outside this feature. Keep the route connected without
    // inventing a loss coefficient or a blade/opening setting.
    pressureloss::ComponentPressureLoss loss;
    loss.component_id = c.id;
    loss.flow_path = pressureloss::FlowPath::Component;
    loss.air_density_kg_m3 = context_.air.density_kg_m3;
    results_[c.id] = {loss};
}

void PressureLossCalculatorVisitor::visit_rectangular_duct(const RectangularDuct &c) {
    delegate(c.id, duct_, pressureloss::FlowPath::Component);
}
void PressureLossCalculatorVisitor::visit_rectangular_elbow(const RectangularElbow &c) {
    delegate(c.id, elbow_, pressureloss::FlowPath::Component);
}
void PressureLossCalculatorVisitor::visit_rectangular_reducer(const RectangularReducer &c) {
    delegate(c.id, reducer_, pressureloss::FlowPath::Component);
}
void PressureLossCalculatorVisitor::visit_rectangular_shoetakeoff(const RectangularShoeTakeoff &c) {
    delegate(c.id, shoe_, pressureloss::FlowPath::Branch);
}
void PressureLossCalculatorVisitor::visit_rectangular_endcap(const RectangularEndcap &) {}
} // namespace dsd::ductsystem
