#include "application/automatic_damper_assigner.hpp"
#include "application/network_analysis_config.hpp"
#include "application/network_pressure_loss.hpp"
#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/pressure_loss_calculator.hpp"
#include "geometry/placement_context_manager.hpp"
#include "geometry/rectangular_geometry_builder.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <set>

namespace dsd::application {
namespace {
using namespace ductsystem;

struct Candidate {
    SheetMetalNode *node;
    std::string owner;
    bool terminal_drop = false;
};

std::optional<int> nearest_candidate(const SheetMetalNode *node, const std::set<int> &eligible) {
    while (node) {
        if (eligible.contains(node->component().id))
            return node->component().id;
        auto parent = node->parent().lock();
        node = parent.get();
    }
    return {};
}
} // namespace

void AutomaticDamperAssigner::assign(DuctSystem &system, NetworkModel &model, const DuctNetwork &network,
                                     const pressureloss::PressureLossTablesManager *tables) const {
    if (!network.damper_configuration)
        return;
    const auto config = *network.damper_configuration;
    config.validate();
    if (model.damper_configuration) {
        if (*model.damper_configuration != config)
            throw std::invalid_argument("Damper configuration changed; rebuild the network model");
        return; // Already assigned; never trim the same duct twice.
    }
    std::map<int, SheetMetalNode *> nodes;
    std::int64_t next_id = 0;
    for (auto *node : system.preorder_traversal()) {
        const int id = node->component().id;
        nodes.emplace(id, node);
        next_id = std::max(next_id, static_cast<std::int64_t>(id) + 1);
    }
    std::vector<Candidate> candidates;
    std::set<int> eligible;
    const auto add = [&](int component, const std::string &owner, bool drop = false) {
        if (eligible.insert(component).second)
            candidates.push_back({nodes.at(component), owner, drop});
    };
    for (const auto &duct : model.topology.ducts) {
        if (!std::holds_alternative<HorizontalDuctAxis>(duct.axis))
            continue;
        bool branch = false;
        if (duct.parent) {
            const auto &parent = model.topology.ducts.at(*duct.parent);
            branch = parent.children.size() > 1 ||
                     std::any_of(model.topology.air_terminals.begin(), model.topology.air_terminals.end(),
                                 [&](const auto &t) { return !t.at_duct_end && t.upstream_duct == *duct.parent; });
            if (network.multi_level && std::holds_alternative<VerticalDuctAxis>(parent.axis))
                branch = true;
        } else if (network.multi_level) {
            branch = true; // Each floor entrance includes the network's first floor.
        }
        if (branch)
            add(duct.component_id, duct.id);
    }
    // A downward inline takeoff creates a separate terminal branch. An end elbow
    // does not create a split and must not add a second damper on that same branch.
    for (const auto &terminal : model.topology.air_terminals) {
        if (terminal.at_duct_end)
            continue;
        const auto &owned = model.item_components.at(terminal.block.id);
        const auto *supplying = nodes.at(model.topology.ducts.at(terminal.upstream_duct).component_id);
        for (const auto &child : supplying->children()) {
            const auto *shoe = dynamic_cast<const RectangularShoeTakeoff *>(&child->component());
            if (!shoe || shoe->orientation != TakeoffOrientation::Downward || !shoe->branch_duct_id ||
                std::find(owned.begin(), owned.end(), shoe->id) == owned.end())
                continue;
            add(*shoe->branch_duct_id, terminal.block.id, true);
        }
    }
    std::optional<int> reference;
    std::optional<std::string> reference_terminal;
    if (config.n_minus_one && !eligible.empty()) {
        auto endpoints = network_route_endpoints(model);
        std::set<std::string> terminals;
        for (const auto &t : model.topology.air_terminals)
            terminals.insert(t.block.id);
        std::erase_if(endpoints, [&](const auto &entry) { return !terminals.contains(entry.second); });
        std::map<std::string, int> terminal_candidates;
        for (const auto &[id, name] : endpoints)
            if (const auto last = nearest_candidate(nodes.at(id), eligible))
                terminal_candidates.emplace(name, *last);
        if (terminal_candidates.size() == 1) {
            reference_terminal = terminal_candidates.begin()->first;
            reference = terminal_candidates.begin()->second;
        } else if (terminal_candidates.size() > 1) {
            if (!tables)
                throw std::invalid_argument("N-1 damper assignment requires the existing pressure-loss tables");
            if (system.config().system_type != SystemType::Supply)
                throw std::invalid_argument("N-1 reference selection currently supports Supply networks only");
            const auto &sizing = network.sizing;
            PressureLossCalculatorVisitor visitor{
                system, *tables, {sizing.air_density_kg_m3, sizing.dynamic_viscosity_pa_s, sizing.roughness_mm / 1000}};
            visitor.calculate();
            const auto tree = pressureloss::PressureLossTree::build(model.system, visitor.results(), endpoints);
            auto routes = tree.terminal_routes();
            std::erase_if(routes, [&](const auto &route) { return !terminal_candidates.contains(route.terminal_id); });
            const auto critical = std::max_element(routes.begin(), routes.end(), [](const auto &a, const auto &b) {
                return a.pressure_loss_pa < b.pressure_loss_pa;
            });
            if (critical == routes.end())
                throw std::invalid_argument("N-1 reference terminal route is missing");
            reference_terminal = critical->terminal_id;
            reference = terminal_candidates.at(*reference_terminal);
        }
    }
    // Validate all target space before changing any tree links or cached geometry.
    for (const auto &candidate : candidates) {
        if (candidate.node->component().id == reference)
            continue;
        const auto &duct = dynamic_cast<const RectangularDuct &>(candidate.node->component());
        const double remaining = duct.length.value_or(0) - config.body_length_mm;
        const double minimum = candidate.terminal_drop ? NetworkAnalysisConfig{}.minimum_offset_straight_length_mm
                                                       : geometry::PLACEMENT_EPS_MM;
        if (!std::isfinite(remaining) || remaining < minimum || remaining <= geometry::PLACEMENT_EPS_MM)
            throw geometry::PlacementError(candidate.owner + ": insufficient straight duct length for a " +
                                           std::to_string(config.body_length_mm) +
                                           " mm damper (available: " + std::to_string(duct.length.value_or(0)) +
                                           " mm; required remaining straight: " + std::to_string(minimum) + " mm)");
        if (!duct.width || !duct.height || !model.placements.contains(duct.id))
            throw std::invalid_argument(candidate.owner + ": damper requires a sized and placed duct");
    }
    const auto insertions = std::count_if(candidates.begin(), candidates.end(), [&](const auto &candidate) {
        return candidate.node->component().id != reference;
    });
    if (insertions > 0 && next_id + insertions - 1 > std::numeric_limits<int>::max())
        throw std::invalid_argument("Component ID limit exceeded");
    geometry::RectangularGeometricRepresentationBuilder builder{system.config().fittings, system.config().system_type};
    std::size_t sequence = 1;
    for (const auto &candidate : candidates) {
        if (candidate.node->component().id == reference)
            continue;
        if (next_id > std::numeric_limits<int>::max())
            throw std::invalid_argument("Component ID limit exceeded");
        auto &duct = dynamic_cast<RectangularDuct &>(candidate.node->component());
        const auto frame = model.placements.at(duct.id);
        const double yaw = std::atan2(-frame.width_axis.x, frame.width_axis.y);
        geometry::Point plan_origin{frame.origin.x, frame.origin.y};
        const auto old_plan = model.plan_geometry.find(duct.id);
        if (old_plan != model.plan_geometry.end() && !old_plan->second.layout_skeleton.empty())
            plan_origin = old_plan->second.layout_skeleton.front().start;
        else if (candidate.terminal_drop) {
            const auto terminal =
                std::find_if(network.air_terminal_blocks_infos.begin(), network.air_terminal_blocks_infos.end(),
                             [&](const auto &t) { return t.id == candidate.owner; });
            if (terminal != network.air_terminal_blocks_infos.end())
                plan_origin = terminal->raw_block.insertion;
        }
        auto equipment = std::make_unique<RectangularDamper>(static_cast<int>(next_id++), duct.flow,
                                                             duct.pressure_level, duct.material, config.type,
                                                             *duct.width, *duct.height, config.body_length_mm);
        const int component_id = equipment->id;
        const double pitch = duct.elevation ? duct.elevation->inlet_pitch : 0;
        equipment->elevation = ElevationProfile{frame.origin.z, frame.at(equipment->length).z, pitch, pitch};
        auto node = std::make_shared<SheetMetalNode>(std::move(equipment));
        if (auto parent = candidate.node->parent().lock())
            parent->insert_between(*candidate.node, node);
        else
            system.dftree().insert_before_root(node);
        duct.length = *duct.length - config.body_length_mm;
        auto &downstream = model.placements.at(duct.id);
        downstream.origin = frame.at(config.body_length_mm);
        if (duct.elevation)
            duct.elevation->inlet_cod_mm = downstream.origin.z;
        model.placements.emplace(component_id, frame);
        const geometry::PlacementContext damper_context{
            geometry::Transform2D{plan_origin, yaw}, geometry::ViewType::Plan, frame.origin.z, config.body_length_mm};
        model.plan_geometry.emplace(
            component_id,
            builder.build_damper(dynamic_cast<const RectangularDamper &>(node->component()), damper_context));
        std::string item_id;
        do {
            item_id = network_item_id("DMP", sequence++);
        } while (model.item_components.contains(item_id));
        model.item_components[item_id] = {component_id};
        model.item_components[candidate.owner].push_back(component_id);
        if (duct.plan_visible) {
            const auto delta = downstream.origin - frame.origin;
            const geometry::PlacementContext context{
                geometry::Transform2D{{plan_origin.x + delta.x, plan_origin.y + delta.y}, yaw},
                geometry::ViewType::Plan, downstream.origin.z, duct.length};
            model.plan_geometry.insert_or_assign(duct.id, builder.build_duct(duct, context));
        }
    }
    model.damper_reference_terminal = reference_terminal;
    model.damper_configuration = config;
}
} // namespace dsd::application
