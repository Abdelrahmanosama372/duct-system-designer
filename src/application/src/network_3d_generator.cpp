#include "application/network_3d_generator.hpp"
#include "application/application.hpp"
#include "application/network_input_resolver.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/visitors/geometry_3d_constructor.hpp"
#include <limits>
#include <numbers>
#include <set>

namespace dsd::application {
namespace {
std::optional<std::pair<double, double>> face_size(const Metadata &metadata) {
    const auto it = metadata.find("face_size");
    if (it == metadata.end())
        return {};
    const auto split = it->second.find_first_of("xX");
    if (split == std::string::npos)
        return {};
    Metadata dimensions{{"width", it->second.substr(0, split)},
                        {"height", it->second.substr(split + 1)}};
    auto w = positive_metadata_value(dimensions, "width"),
         h = positive_metadata_value(dimensions, "height");
    if (!w || !h)
        return {};
    return std::pair{*w, *h};
}
} // namespace
Model3DExport DsdApplication::prepare_3d_export(const std::vector<std::string> &ids,
                                                const Model3DContent &content) const {
    if (ids.empty())
        throw std::invalid_argument("Select at least one registered network");
    Model3DExport result;
    std::set<std::string> visited;
    for (const auto &id : ids) {
        if (!visited.insert(id).second)
            throw std::invalid_argument("Duplicate network in 3D export");
        auto solids = Network3DGenerator{}.generate(registered_network_record(id), content);
        result.solids.insert(result.solids.end(), std::make_move_iterator(solids.begin()),
                             std::make_move_iterator(solids.end()));
    }
    if (result.solids.empty())
        throw std::invalid_argument("The selected networks contain no exportable components");
    return result;
}
std::vector<Model3DSolid> Network3DGenerator::generate(const RegisteredNetwork &record,
                                                       const Model3DContent &content) const {
    if (!content.any())
        throw std::invalid_argument("Select at least one 3D model component type");
    if (!record.consistent())
        throw std::invalid_argument(record.network.id + ": missing source entities");
    if (!record.model || !record.model->system)
        throw std::invalid_argument(
            record.network.id +
            ": shared duct-system model is missing; register the network again");
    const auto &model = *record.model;
    const auto &network = record.network;
    const auto layer = record.geometry_settings && !record.geometry_settings->duct_layer.empty()
                           ? record.geometry_settings->duct_layer
                           : L"M-HVAC-DUCT";
    ductsystem::Geometry3DConstructorVisitor visitor{*model.system, model.placements};
    visitor.construct();
    std::map<int, bool> ducts;
    std::map<int, std::string> owners;
    for (const auto *node : model.system->preorder_traversal())
        ducts.emplace(node->component().id, dynamic_cast<const ductsystem::RectangularDuct *>(
                                                &node->component()) != nullptr);
    // Prefer specific terminal ownership over the terminal's shared source
    // component list.
    for (const auto &[id, components] : model.item_components)
        if (id.starts_with("DUCT-"))
            for (int component : components)
                owners.emplace(component, id);
    for (const auto &[id, components] : model.item_components)
        for (int component : components)
            owners.try_emplace(component, id);
    for (const auto &[id, components] : model.item_components)
        if (id.starts_with("DMP-"))
            for (int component : components)
                owners.insert_or_assign(component, id);
    std::vector<Model3DSolid> result;
    for (const auto &solid : visitor.representations()) {
        if (ducts.at(solid.component_id) ? !content.ducts : !content.fittings)
            continue;
        result.push_back({network.id, owners.at(solid.component_id), solid.component_id, layer,
                          network.color_index, false, solid.definition});
    }
    if (content.air_terminals) {
        std::int64_t next = 0;
        for (const auto &[id, is_duct] : ducts) {
            (void)is_duct;
            next = std::max(next, static_cast<std::int64_t>(id) + 1);
        }
        for (const auto &terminal : model.topology.air_terminals) {
            const auto face = face_size(terminal.block.metadata);
            if (!face)
                continue;
            const auto &block = terminal.block.raw_block;
            const auto width = positive_metadata_value(terminal.block.metadata, "width");
            const auto height = positive_metadata_value(terminal.block.metadata, "height");
            const auto elevation = terminal.absolute_neck_elevation ? terminal.absolute_neck_elevation : positive_metadata_value(terminal.block.metadata, "elevation");
            if (!width || !height || !elevation)
                throw std::invalid_argument(
                    terminal.block.id + ": terminal neck dimensions and elevation are required");
            if (next > std::numeric_limits<int>::max())
                throw std::invalid_argument("3D component ID limit exceeded");
            const auto frame = geometry::ComponentPlacement3D::from_angles(
                {block.insertion.x, block.insertion.y, *elevation},
                block.rotation - std::numbers::pi / 2, -std::numbers::pi / 2);
            result.push_back(
                {network.id, terminal.block.id, static_cast<int>(next++), layer,
                 network.color_index, true,
                 geometry::LoftedSolid{
                     geometry::rectangular_section(frame, *width, *height),
                     geometry::rectangular_section(frame, face->first, face->second, 50)}});
        }
    }
    return result;
}
} // namespace dsd::application
