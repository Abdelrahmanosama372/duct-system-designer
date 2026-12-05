#include "pressureloss/calculation_strategy.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "pressureloss/duct_friction_calculator.hpp"
namespace dsd::pressureloss {
using namespace ductsystem;
namespace {
double required(std::optional<double> value, const char *name) {
    if (!value || !std::isfinite(*value) || *value <= 0)
        throw std::invalid_argument(std::string("Pressure-loss calculation requires positive ") +
                                    name);
    return *value;
}
ComponentPressureLoss result(int id, FlowPath path, FlowSection reference, const AirProperties &air,
                             double coefficient, std::vector<TableCoefficient> coefficients = {}) {
    const double velocity = reference.velocity_m_s();
    const double energy = velocity * velocity / 2;
    const double loss = coefficient * air.density_kg_m3 * energy;
    if (!std::isfinite(coefficient) || !std::isfinite(loss))
        throw std::invalid_argument("Pressure loss exceeds numeric range");
    return {id,          path, reference.flow_cfm,     velocity, energy, air.density_kg_m3,
            coefficient, loss, std::move(coefficients)};
}
} // namespace
const SheetMetalNode *
PressureLossCalculationContext::upstream_duct(const SheetMetalNode &node) const {
    auto parent = node.parent().lock();
    while (parent) {
        if (dynamic_cast<const RectangularDuct *>(&parent->component()))
            return parent.get();
        parent = parent->parent().lock();
    }
    return nullptr;
}
const SheetMetalNode *PressureLossCalculationContext::first_duct(const SheetMetalNode &node) const {
    if (dynamic_cast<const RectangularDuct *>(&node.component()))
        return &node;
    if (dynamic_cast<const RectangularShoeTakeoff *>(&node.component()) ||
        dynamic_cast<const RectangularEndcap *>(&node.component()) || node.children().size() != 1)
        return nullptr;
    return first_duct(*node.children().front());
}
const SheetMetalNode *
PressureLossCalculationContext::straight_continuation(const SheetMetalNode &node) const {
    const SheetMetalNode *found = nullptr;
    for (const auto &child : node.children()) {
        if (dynamic_cast<const RectangularShoeTakeoff *>(&child->component()) ||
            dynamic_cast<const RectangularEndcap *>(&child->component()))
            continue;
        const auto *duct = first_duct(*child);
        if (!duct)
            continue;
        if (found)
            throw std::invalid_argument("Ambiguous takeoff straight continuation");
        found = duct;
    }
    return found;
}
FlowSection PressureLossCalculationContext::section(const SheetMetalComponent &c) const {
    const auto &rectangle = dynamic_cast<const RectangularSheetMetalComponent &>(c);
    return {required(rectangle.width, "width"), required(rectangle.height, "height"), c.flow};
}
double PressureLossCalculationContext::lookup(ComponentType type, const std::string &role,
                                              const PressureLossComponentInfo &info,
                                              std::vector<TableCoefficient> &coefficients) const {
    const auto override = table_overrides.find({type, role});
    const auto table =
        tables.table(system.config().system_type, type, role,
                     override == table_overrides.end() ? std::string{} : override->second);
    const double value = table->lookup(info);
    coefficients.push_back({role, table->id(), value});
    return value;
}
std::vector<ComponentPressureLoss> DuctPressureLossCalculationStrategy::calculate(
    const SheetMetalNode &node, const PressureLossCalculationContext &context) const {
    const auto &c = dynamic_cast<const RectangularDuct &>(node.component());
    const DuctPressureLossInfo info{context.section(c), required(c.length, "duct length")};
    const DuctFrictionCalculator friction{context.air};
    const double diameter =
        friction.equivalent_diameter_mm(info.section.width_mm, info.section.height_mm);
    const double loss =
        friction.pressure_loss_pa_m(info.section.flow_cfm, diameter) * info.length_mm / 1000;
    // Express equivalent-round friction against actual rectangular-section velocity for reporting.
    const double velocity = info.section.velocity_m_s();
    const double coefficient = loss / (context.air.density_kg_m3 * velocity * velocity / 2);
    return {result(c.id, FlowPath::Component, info.section, context.air, coefficient)};
}
std::vector<ComponentPressureLoss> ElbowPressureLossCalculationStrategy::calculate(
    const SheetMetalNode &node, const PressureLossCalculationContext &context) const {
    const auto &c = dynamic_cast<const RectangularElbow &>(node.component());
    const auto radius =
        c.centerline_radius(context.system.config().fittings.elbow_inside_radius_ratio);
    const ElbowPressureLossInfo info{context.section(c), required(radius, "centerline radius"),
                                     c.angle, c.orientation != ElbowOrientation::Horizontal};
    std::vector<TableCoefficient> coefficients;
    const double base =
        context.lookup(ComponentType::Elbow, "base_coefficient", info, coefficients);
    const double factor = context.lookup(ComponentType::Elbow, "angle_factor", info, coefficients);
    return {result(c.id, FlowPath::Component, info.section, context.air, base * factor,
                   std::move(coefficients))};
}
std::vector<ComponentPressureLoss> ReducerPressureLossCalculationStrategy::calculate(
    const SheetMetalNode &node, const PressureLossCalculationContext &context) const {
    const auto &c = dynamic_cast<const RectangularReducer &>(node.component());
    const ReducerPressureLossInfo info{
        {required(c.inlet_width, "inlet width"), required(c.inlet_height, "inlet height"), c.flow},
        {required(c.outlet_width, "outlet width"), required(c.outlet_height, "outlet height"),
         c.flow},
        required(c.length, "transition length")};
    std::vector<TableCoefficient> coefficients;
    const double coefficient =
        context.lookup(ComponentType::Reducer, "coefficient", info, coefficients);
    return {result(c.id, FlowPath::Component, info.outlet, context.air, coefficient,
                   std::move(coefficients))};
}
std::vector<ComponentPressureLoss> ShoeTakeoffPressureLossCalculationStrategy::calculate(
    const SheetMetalNode &node, const PressureLossCalculationContext &context) const {
    const auto &c = dynamic_cast<const RectangularShoeTakeoff &>(node.component());
    const auto *upstream = context.upstream_duct(node);
    if (!upstream)
        throw std::invalid_argument("Takeoff has no common duct");
    const auto common = context.section(upstream->component());
    const auto branch = context.section(c);
    const auto *continuation = context.straight_continuation(*upstream);
    const auto straight = continuation ? context.section(continuation->component())
                                       : FlowSection{common.width_mm, common.height_mm, 0};
    const ShoeTakeoffPressureLossInfo info{common, branch, straight};
    std::vector<TableCoefficient> branch_coefficients;
    const double cb = branch.flow_cfm > 0 ? context.lookup(ComponentType::ShoeTakeoff, "branch",
                                                           info, branch_coefficients)
                                          : 0;
    std::vector<ComponentPressureLoss> losses{
        result(c.id, FlowPath::Branch, branch, context.air, cb, std::move(branch_coefficients))};
    if (continuation && straight.flow_cfm > 0) {
        std::vector<TableCoefficient> straight_coefficients;
        const double cs =
            context.lookup(ComponentType::ShoeTakeoff, "straight", info, straight_coefficients);
        losses.push_back(result(c.id, FlowPath::Straight, straight, context.air, cs,
                                std::move(straight_coefficients)));
    }
    return losses;
}
} // namespace dsd::pressureloss
