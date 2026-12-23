#include "application/network_duct_metadata.hpp"
#include "application/network_input_resolver.hpp"
#include "application/network_model_builder.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "geometry/placement_context_manager.hpp"
#include "multi_level_assembly.hpp"
#include <functional>
#include <numbers>

namespace dsd::application::detail {
namespace {
using namespace ductsystem;

template <class T> std::unique_ptr<SheetMetalComponent> copy_if(const SheetMetalComponent &component) {
    if (const auto *value = dynamic_cast<const T *>(&component))
        return std::make_unique<T>(*value);
    return {};
}

std::unique_ptr<SheetMetalComponent> copy_component(const SheetMetalComponent &c) {
    if (auto copy = copy_if<RectangularDuct>(c))
        return copy;
    if (auto copy = copy_if<RectangularElbow>(c))
        return copy;
    if (auto copy = copy_if<RectangularReducer>(c))
        return copy;
    if (auto copy = copy_if<RectangularShoeTakeoff>(c))
        return copy;
    if (auto copy = copy_if<RectangularEndcap>(c))
        return copy;
    throw std::invalid_argument("Unsupported component while assembling floor model");
}

void append_floor(MultiLevelAssembly &a, const std::vector<std::size_t> &indices, const FittingSizingConfig &fittings) {
    auto local = a.inputs.network;
    local.multi_level.reset();
    local.single_level.reset();
    local.flow_source = NetworkFlowSource::ManualDuctFlows;
    local.segmented_lines_infos.clear();
    local.lines.clear();
    local.air_terminal_blocks_infos.clear();
    local.damper_blocks_infos.clear();
    const auto &topology = a.inputs.topology;
    std::map<std::string, std::size_t> members;
    for (auto index : indices) {
        const auto &duct = topology.ducts[index];
        members.emplace(duct.id, index);
        local.segmented_lines_infos.push_back(
            {duct.id, duct.line, duct_metadata(a.inputs.network, duct.id), {{duct.id, 0}}});
        local.lines.push_back({duct.id, L"Ducts", {duct.line.start, duct.line.end}});
    }
    local.root = local.lines.front();
    local.network_ids_tree.root_id = local.segmented_lines_infos.front().id;
    for (const auto &terminal : topology.air_terminals)
        if (members.contains(topology.ducts[terminal.upstream_duct].id))
            local.air_terminal_blocks_infos.push_back(terminal.block);
    for (const auto &damper : topology.dampers)
        if (members.contains(topology.ducts[damper.upstream_duct].id))
            local.damper_blocks_infos.push_back(damper.block);
    const auto floor = NetworkModelBuilder{}.build(local, fittings);
    a.config.emplace(floor.system->config());
    const auto &axis = std::get<HorizontalDuctAxis>(topology.ducts[indices.front()].axis);
    const auto translation = a.inputs.levels.at(axis.level_id).translation;
    std::map<int, std::shared_ptr<SheetMetalNode>> nodes;
    std::function<std::shared_ptr<SheetMetalNode>(const SheetMetalNode &)> clone = [&](const auto &source) {
        auto component = copy_component(source.component());
        component->id = a.next_id++;
        auto &rectangle = dynamic_cast<RectangularSheetMetalComponent &>(*component);
        if (rectangle.elevation) {
            rectangle.elevation->inlet_cod_mm += translation.z;
            rectangle.elevation->outlet_cod_mm += translation.z;
        }
        const int id = component->id;
        auto node = std::make_shared<SheetMetalNode>(std::move(component));
        nodes.emplace(source.component().id, node);
        auto frame = floor.placements.at(source.component().id);
        frame.origin = frame.origin + translation;
        a.model.placements.emplace(id, frame);
        if (const auto found = floor.plan_geometry.find(source.component().id); found != floor.plan_geometry.end()) {
            auto representation = found->second;
            representation.component_id = id;
            a.model.plan_geometry.emplace(id, std::move(representation));
        }
        for (const auto &child : source.children())
            node->add_child(clone(*child));
        return node;
    };
    clone(floor.system->dftree().root());
    for (const auto *source : floor.system->preorder_traversal()) {
        if (auto *shoe = dynamic_cast<RectangularShoeTakeoff *>(&nodes.at(source->component().id)->component());
            shoe && shoe->branch_duct_id)
            shoe->branch_duct_id = nodes.at(*shoe->branch_duct_id)->component().id;
    }
    for (const auto &duct : floor.topology.ducts) {
        const auto index = members.at(duct.id);
        a.ducts[index] = nodes.at(duct.component_id);
        a.model.topology.ducts[index].component_id = a.ducts[index]->component().id;
        auto &copy = dynamic_cast<RectangularDuct &>(a.ducts[index]->component());
        copy.ref_line_id = copy.id;
    }
    for (const auto &[owner, components] : floor.item_components)
        for (int id : components)
            a.model.item_components[owner].push_back(nodes.at(id)->component().id);
}
} // namespace

MultiLevelAssembly assemble_multi_level_floors(const DuctNetwork &network,
                                               const ductsystem::FittingSizingConfig &fittings) {
    MultiLevelAssembly a{resolve_multi_level_model_inputs(network), {}, {}, {}, 0};
    a.model.topology = a.inputs.topology;
    a.ducts.resize(a.inputs.topology.ducts.size());
    const auto &ducts = a.inputs.topology.ducts;
    std::vector<geometry::PlacementError> placement_failures;
    for (std::size_t root = 0; root < ducts.size(); ++root) {
        if (!std::holds_alternative<HorizontalDuctAxis>(ducts[root].axis))
            continue;
        if (ducts[root].parent && std::holds_alternative<HorizontalDuctAxis>(ducts[*ducts[root].parent].axis))
            continue;
        std::vector<std::size_t> indices;
        std::function<void(std::size_t)> collect = [&](auto i) {
            indices.push_back(i);
            for (auto child : ducts[i].children)
                if (std::holds_alternative<HorizontalDuctAxis>(ducts[child].axis))
                    collect(child);
        };
        collect(root);
        try {
            append_floor(a, indices, fittings);
        } catch (const geometry::PlacementFailures &failure) {
            placement_failures.insert(placement_failures.end(), failure.issues.begin(), failure.issues.end());
        } catch (const geometry::PlacementError &failure) {
            placement_failures.push_back(failure);
        }
    }
    if (!placement_failures.empty())
        throw geometry::PlacementFailures(std::move(placement_failures));
    for (std::size_t i = 0; i < ducts.size(); ++i) {
        const auto &info = ducts[i];
        const auto *axis = std::get_if<VerticalDuctAxis>(&info.axis);
        if (!axis)
            continue;
        const auto &lower = ducts[a.inputs.connection_ducts.at(axis->lower_connection_id)];
        const double length = *info.cod_elevation - *lower.cod_elevation;
        auto component = std::make_unique<ductsystem::RectangularDuct>(
            a.next_id++, info.flow, a.config->pressure_level, a.config->material, info.width, info.height, length);
        component->elevation = ductsystem::ElevationProfile{*info.cod_elevation, *lower.cod_elevation,
                                                            -std::numbers::pi / 2, -std::numbers::pi / 2};
        const auto center = a.inputs.connection_centers.at(axis->upper_connection_id);
        const auto attached = a.inputs.connection_ducts.at(axis->upper_connection_id);
        const auto level = std::get<HorizontalDuctAxis>(ducts[attached].axis).level_id;
        const auto offset = a.inputs.levels.at(level).translation;
        const auto line = ducts[attached].line;
        const double yaw = std::atan2(line.end.y - line.start.y, line.end.x - line.start.x);
        const auto id = component->id;
        a.model.placements.emplace(
            id, geometry::ComponentPlacement3D::from_angles(
                    {center.x + offset.x, center.y + offset.y, *info.cod_elevation}, yaw, -std::numbers::pi / 2));
        a.model.item_components[info.id].push_back(id);
        a.model.topology.ducts[i].component_id = id;
        a.ducts[i] = std::make_shared<ductsystem::SheetMetalNode>(std::move(component));
    }
    // Terminal bodies use model coordinates; drawing inputs remain unchanged.
    for (auto &terminal : a.model.topology.air_terminals) {
        const auto &axis = std::get<HorizontalDuctAxis>(ducts[terminal.upstream_duct].axis);
        const auto offset = a.inputs.levels.at(axis.level_id).translation;
        terminal.block.raw_block.insertion.x += offset.x;
        terminal.block.raw_block.insertion.y += offset.y;
        terminal.absolute_neck_elevation =
            positive_metadata_value(terminal.block.metadata, "elevation").value() + offset.z;
    }
    return a;
}
} // namespace dsd::application::detail
