#include "application/multi_level_model_inputs.hpp"
#include "application/multi_level_drawing.hpp"
#include "application/network_duct_metadata.hpp"
#include "application/network_input_resolver.hpp"
#include "sizing/equal_friction.hpp"
#include "sizing/equal_velocity.hpp"
#include <set>

namespace dsd::application {
MultiLevelModelInputs resolve_multi_level_model_inputs(const DuctNetwork &network) {
    if (!network.multi_level)
        throw std::invalid_argument("Multi-level definition is missing");
    MultiLevelModelInputs result{network, TopologyAnalyzer{}.analyze(network), {}, {}, {}};
    auto &topology = result.topology;
    NetworkInputResolver resolver;
    if (!resolver.resolve_flows(network, topology))
        throw std::invalid_argument("Cannot resolve multi-level flows");
    std::unique_ptr<sizing::DuctSizer> sizer;
    if (network.sizing.method == NetworkSizingMethod::EqualFriction)
        sizer = std::make_unique<sizing::EqualFrictionDuctSizer>(network.sizing.to_sizer_config());
    else
        sizer = std::make_unique<sizing::EqualVelocityDuctSizer>(network.sizing.to_sizer_config());
    for (auto &duct : topology.ducts) {
        const auto size = resolver.resolve_dimensions(
            duct, *sizer, duct.parent ? topology.ducts[*duct.parent].width : std::nullopt);
        duct.width = size.width;
        duct.height = size.height;
        auto &metadata = duct_metadata(result.network, duct.id);
        metadata["flow"] = network_flow_text(duct.flow);
        metadata["width"] = network_flow_text(duct.width);
        metadata["height"] = network_flow_text(duct.height);
        if (const auto *axis = std::get_if<HorizontalDuctAxis>(&duct.axis)) {
            const auto &levels = network.multi_level->levels;
            const auto level = std::find_if(levels.begin(), levels.end(), [&](const auto &l) {
                return l.level_id == axis->level_id;
            });
            duct.cod_elevation =
                resolver.cod_elevation(metadata, size.height) + level->floor_elevation_mm;
        }
    }
    std::map<std::string, std::string> connection_levels;
    for (const auto &riser : network.multi_level->risers) {
        for (const auto &connection : riser.connections) {
            std::vector<LineInfo> segments;
            const auto &levels = network.multi_level->levels;
            const auto &level = *std::find_if(levels.begin(), levels.end(), [&](const auto &l) {
                return l.level_id == connection.level_id;
            });
            for (const auto &s : network.segmented_lines_infos)
                if (std::find(level.item_ids.begin(), level.item_ids.end(), s.id) !=
                    level.item_ids.end())
                    segments.push_back(s);
            const auto attached = connection_attachment(connection, segments,
                                                        network.options.connection_tolerance_mm);
            const auto duct = std::find_if(topology.ducts.begin(), topology.ducts.end(),
                                           [&](const auto &d) { return d.id == attached.first; });
            const auto index = static_cast<std::size_t>(duct - topology.ducts.begin());
            const auto center = rectangle_center(connection.indicator_outline);
            result.connection_ducts.emplace(connection.id, index);
            result.connection_centers.emplace(connection.id, center);
            connection_levels.emplace(connection.id, connection.level_id);
            if (std::hypot(duct->line.start.x - attached.second.x,
                           duct->line.start.y - attached.second.y) <=
                network.options.connection_tolerance_mm)
                duct->line.start = center;
            else
                duct->line.end = center;
        }
    }
    const auto root_level = std::get<HorizontalDuctAxis>(topology.ducts.front().axis).level_id;
    for (const auto &level : network.multi_level->levels)
        if (level.level_id == root_level)
            result.levels.emplace(root_level, LevelPlacement{{0, 0, level.floor_elevation_mm}});
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto &riser : network.multi_level->risers) {
            for (const auto &span : riser.spans) {
                const auto upper = connection_levels.at(span.upper_connection_id),
                           lower = connection_levels.at(span.lower_connection_id);
                if (!result.levels.contains(upper))
                    continue;
                const auto a = result.connection_centers.at(span.upper_connection_id),
                           b = result.connection_centers.at(span.lower_connection_id);
                const auto origin = result.levels.at(upper).translation;
                const auto &levels = network.multi_level->levels;
                const auto floor = std::find_if(levels.begin(), levels.end(),
                                                [&](const auto &l) { return l.level_id == lower; });
                LevelPlacement placement{
                    {origin.x + a.x - b.x, origin.y + a.y - b.y, floor->floor_elevation_mm}};
                if (const auto found = result.levels.find(lower); found != result.levels.end()) {
                    if (std::hypot(found->second.translation.x - placement.translation.x,
                                   found->second.translation.y - placement.translation.y) >
                        network.options.connection_tolerance_mm)
                        throw std::invalid_argument(
                            "Riser positions require conflicting floor translations");
                } else {
                    result.levels.emplace(lower, placement);
                    changed = true;
                }
            }
        }
    }
    if (result.levels.size() != static_cast<std::size_t>(std::count_if(
        network.multi_level->levels.begin(),network.multi_level->levels.end(),
        [](const auto& level){return !level.item_ids.empty();})))
        throw std::invalid_argument("A participating level is not connected to the root level");
    for (auto &duct : topology.ducts) {
        if (const auto *axis = std::get_if<VerticalDuctAxis>(&duct.axis)) {
            const auto &upper =
                topology.ducts[result.connection_ducts.at(axis->upper_connection_id)];
            const auto &lower =
                topology.ducts[result.connection_ducts.at(axis->lower_connection_id)];
            if (*upper.cod_elevation <= *lower.cod_elevation)
                throw std::invalid_argument(duct.id + ": riser must descend in absolute COD");
            duct.cod_elevation = upper.cod_elevation;
        }
    }
    return result;
}
} // namespace dsd::application
