#pragma once
#include "application/reports/report_data.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include <algorithm>
#include <functional>
namespace dsd::application::reports::detail {
inline double dimension(std::optional<double> value) {
    if (!value || !std::isfinite(*value) || *value <= 0)
        throw std::invalid_argument("Report requires fully sized components");
    return *value;
}
inline std::string name(const ductsystem::SheetMetalComponent &c) {
    if (dynamic_cast<const ductsystem::RectangularDuct *>(&c))
        return "Duct";
    if (dynamic_cast<const ductsystem::RectangularElbow *>(&c))
        return "Elbow";
    if (dynamic_cast<const ductsystem::RectangularReducer *>(&c))
        return "Transition";
    if (dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&c))
        return "Shoe Takeoff";
    if (dynamic_cast<const ductsystem::RectangularEndcap *>(&c))
        return "End Cap";
    throw std::invalid_argument("Unsupported report component");
}
inline std::map<int, std::string> endpoints(const NetworkModel &model) {
    std::map<int, std::string> result;
    for (const auto &terminal : model.topology.air_terminals) {
        const auto &ids = model.item_components.at(terminal.block.id);
        std::optional<int> found;
        for (const auto *node : model.system->preorder_traversal())
            if (node->children().empty() &&
                !dynamic_cast<const ductsystem::RectangularEndcap *>(&node->component()) &&
                std::find(ids.begin(), ids.end(), node->component().id) != ids.end()) {
                if (found)
                    throw std::invalid_argument("Ambiguous report terminal endpoint");
                found = node->component().id;
            }
        if (!found || !result.emplace(*found, terminal.block.id).second)
            throw std::invalid_argument("Missing or shared report terminal endpoint");
    }
    return result;
}
inline std::string source_id(const NetworkModel &model, int id) {
    for (const auto &[item, components] : model.item_components)
        if (item.starts_with("DUCT-") &&
            std::find(components.begin(), components.end(), id) != components.end())
            return item;
    return {};
}
} // namespace dsd::application::reports::detail
