#include "application/network_model_builder.hpp"
#include "application/multi_level_model_builder.hpp"
#include "application/network_elevation_planner.hpp"
#include "application/network_input_resolver.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/geometry_constructor.hpp"
#include "geometry/placement_context_manager.hpp"
#include "geometry/rectangular_geometry_builder.hpp"
#include "sizing/equal_friction.hpp"
#include "sizing/equal_velocity.hpp"
#include <algorithm>
#include <numbers>
#include <stdexcept>

namespace dsd::application {
namespace {
ductsystem::Material material(NetworkMaterial value) {
    switch (value) {
    case NetworkMaterial::GalvanizedSteel:
        return ductsystem::Material::GalvanizedSteel;
    case NetworkMaterial::StainlessSteel:
        return ductsystem::Material::StainlessSteel;
    case NetworkMaterial::Aluminum:
        return ductsystem::Material::Aluminum;
    case NetworkMaterial::CarbonSteel:
        return ductsystem::Material::CarbonSteel;
    }
    throw std::invalid_argument("Unsupported network material");
}

ductsystem::SystemType system_type(NetworkSystemType value) {
    switch (value) {
    case NetworkSystemType::Supply:
        return ductsystem::SystemType::Supply;
    case NetworkSystemType::Return:
        return ductsystem::SystemType::Return;
    case NetworkSystemType::Exhaust:
        return ductsystem::SystemType::Exhaust;
    }
    throw std::invalid_argument("Unsupported network system type");
}

geometry::SpatialPlacements spatial_placements(ductsystem::DuctSystem &system, const NetworkTopology &topology,
                                               const std::map<int, geometry::PlacementContext> &contexts,
                                               const std::map<std::string, std::vector<int>> &owners) {
    using namespace ductsystem;
    using geometry::ComponentPlacement3D;
    geometry::SpatialPlacements result;
    std::map<int, SheetMetalNode *> nodes;
    for (auto *node : system.preorder_traversal()) {
        const auto &c = dynamic_cast<const RectangularSheetMetalComponent &>(node->component());
        nodes.emplace(c.id, node);
        if (!c.plan_visible)
            continue;
        const auto &context = contexts.at(c.id);
        const double z = c.elevation ? c.elevation->inlet_cod_mm : context.elevation;
        const double pitch = c.elevation ? c.elevation->inlet_pitch : 0;
        auto f = ComponentPlacement3D::from_angles({context.transform.origin.x, context.transform.origin.y, z},
                                                   context.transform.angle, pitch);
        if (const auto *elbow = dynamic_cast<const RectangularElbow *>(&c);
            elbow && elbow->orientation == ElbowOrientation::Horizontal) {
            const double setback = *elbow->centerline_radius(system.config().fittings.elbow_inside_radius_ratio) *
                                   std::tan(std::abs(elbow->angle) / 2);
            f.origin = f.at(-setback);
        }
        result.emplace(c.id, f);
    }
    for (const auto &terminal : topology.air_terminals) {
        const auto parent_id = topology.ducts[terminal.upstream_duct].component_id;
        auto *parent_node = nodes.at(parent_id);
        auto &parent = dynamic_cast<RectangularDuct &>(parent_node->component());
        const auto parent_frame = result.at(parent_id);
        const double yaw = std::atan2(parent_frame.longitudinal_axis.y, parent_frame.longitudinal_axis.x);
        std::shared_ptr<SheetMetalNode> connection;
        if (terminal.at_duct_end) {
            for (const auto &child : parent_node->children()) {
                const auto *elbow = dynamic_cast<const RectangularElbow *>(&child->component());
                if (elbow && elbow->purpose == ElbowPurpose::Terminal) {
                    connection = child;
                    break;
                }
            }
            if (!connection)
                throw std::invalid_argument("Terminal elbow is missing");
            const double rho = *dynamic_cast<const RectangularElbow &>(connection->component())
                                    .centerline_radius(system.config().fittings.elbow_inside_radius_ratio);
            const auto &at = terminal.block.raw_block.insertion;
            auto f = ComponentPlacement3D::from_angles({at.x, at.y, parent.elevation->outlet_cod_mm}, yaw);
            f.origin = f.at(-rho);
            const auto displacement = f.origin - parent_frame.origin;
            const double length = displacement.x * std::cos(yaw) + displacement.y * std::sin(yaw);
            if (length <= geometry::PLACEMENT_EPS_MM)
                throw std::invalid_argument(terminal.block.id + ": terminal elbow leaves no usable duct length");
            // Physical tangent length; the cached plan retains its centered terminal symbol.
            parent.length = length;
            result.insert_or_assign(connection->component().id, f);
        } else {
            for (const auto &child : parent_node->children()) {
                const auto *shoe = dynamic_cast<const RectangularShoeTakeoff *>(&child->component());
                if (!shoe || shoe->orientation != TakeoffOrientation::Downward ||
                    std::find(owners.at(terminal.block.id).begin(), owners.at(terminal.block.id).end(), shoe->id) ==
                        owners.at(terminal.block.id).end())
                    continue;
                connection = child;
                break;
            }
            if (!connection)
                throw std::invalid_argument("Terminal takeoff is missing");
            const auto &at = terminal.block.raw_block.insertion;
            result.emplace(
                connection->component().id,
                ComponentPlacement3D::from_angles({at.x, at.y, parent.elevation->outlet_cod_mm - *parent.height / 2},
                                                  yaw, -std::numbers::pi / 2));
        }
        auto current = connection;
        while (!current->children().empty()) {
            if (current->children().size() != 1)
                throw std::invalid_argument("Ambiguous terminal connection");
            current = current->children().front();
            const auto &c = dynamic_cast<const RectangularSheetMetalComponent &>(current->component());
            const auto &at = terminal.block.raw_block.insertion;
            result.emplace(c.id, ComponentPlacement3D::from_angles({at.x, at.y, c.elevation->inlet_cod_mm}, yaw,
                                                                   -std::numbers::pi / 2));
        }
    }
    return result;
}
} // namespace

NetworkModel NetworkModelBuilder::build(const DuctNetwork &network,
                                        const ductsystem::FittingSizingConfig &fittings) const {
    if (network.multi_level)
        return MultiLevelNetworkModelBuilder{}.build(network, fittings);
    NetworkModel result;
    result.topology = topology_analyzer_.analyze(network);
    if (!NetworkInputResolver{}.resolve_flows(network, result.topology))
        throw std::invalid_argument("Cannot build a model with unresolved terminal-derived flows");
    auto system = system_builder_.build(network.id, result.topology,
                                        {material(network.material), ductsystem::PressureLevel::LowPressure, fittings,
                                         system_type(network.system_type)},
                                        network.options.connection_tolerance_mm);
    const auto config = network.sizing.to_sizer_config();
    std::unique_ptr<sizing::DuctSizer> sizer;
    if (network.sizing.method == NetworkSizingMethod::EqualFriction)
        sizer = std::make_unique<sizing::EqualFrictionDuctSizer>(config);
    else
        sizer = std::make_unique<sizing::EqualVelocityDuctSizer>(config);
    system_sizer_.size_ducts(system, *sizer);
    system_sizer_.insert_reducers(system);
    system_sizer_.size_fittings(system);
    std::map<int, geometry::Line> sources;
    std::map<int, std::string> source_labels;
    for (const auto &info : result.topology.ducts) {
        sources.emplace(info.component_id, info.line);
        source_labels.emplace(info.component_id, info.id);
        result.item_components[info.id].push_back(info.component_id);
    }
    geometry::PlacementContextManager flat_placement{
        system.dftree(), geometry::SourceGeometryRepository{sources}, {}, source_labels};
    geometry::RectangularGeometricRepresentationBuilder builder{fittings, system.config().system_type};
    ductsystem::GeometryConstructorVisitor flat_visitor{flat_placement, builder};
    flat_visitor.construct();
    std::map<int, geometry::PlacementContext> flat_contexts;
    for (const auto *node : system.preorder_traversal())
        flat_contexts.emplace(node->component().id, flat_placement.find_context(node->component()));
    auto elevation_plan = NetworkElevationPlanner{}.plan(system, result.topology, network,
                                                         flat_visitor.representations(), std::move(flat_contexts));
    // Fittings belong to their upstream source item; equipment also maps to its
    // connection.
    for (const auto *node : system.preorder_traversal()) {
        if (sources.contains(node->component().id))
            continue;
        if (const auto owner = elevation_plan.owners.find(node->component().id); owner != elevation_plan.owners.end()) {
            result.item_components[owner->second].push_back(node->component().id);
            continue;
        }
        auto parent = node->parent().lock();
        while (parent && !sources.contains(parent->component().id))
            parent = parent->parent().lock();
        if (parent)
            for (const auto &info : result.topology.ducts)
                if (info.component_id == parent->component().id)
                    result.item_components[info.id].push_back(node->component().id);
    }
    const auto map_equipment = [&](const auto &items) {
        for (const auto &item : items) {
            const auto &duct = result.topology.ducts[item.upstream_duct];
            auto &components = result.item_components[item.block.id];
            const auto &source_components = result.item_components.at(duct.id);
            components.insert(components.end(), source_components.begin(), source_components.end());
            std::sort(components.begin(), components.end());
            components.erase(std::unique(components.begin(), components.end()), components.end());
        }
    };
    map_equipment(result.topology.air_terminals);
    map_equipment(result.topology.dampers);
    const auto plan_contexts = elevation_plan.contexts;
    geometry::PlacementContextManager placement{system.dftree(), geometry::SourceGeometryRepository{std::move(sources)},
                                                std::move(elevation_plan.contexts), std::move(source_labels)};
    ductsystem::GeometryConstructorVisitor visitor{placement, builder};
    visitor.construct();
    result.plan_geometry = visitor.representations();
    result.placements = spatial_placements(system, result.topology, plan_contexts, result.item_components);
    if (network.single_level) {
        validate_building_levels({*network.single_level});
        const double floor = network.single_level->elevation_mm;
        for (auto &[id, frame] : result.placements)
            frame.origin.z += floor;
        for (auto &terminal : result.topology.air_terminals)
            if (const auto neck = positive_metadata_value(terminal.block.metadata, "elevation"))
                terminal.absolute_neck_elevation = *neck + floor;
    }
    result.system = std::make_shared<const ductsystem::DuctSystem>(std::move(system));
    return result;
}
} // namespace dsd::application
