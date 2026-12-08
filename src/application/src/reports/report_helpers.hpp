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
    return network_route_endpoints(model);
}

inline std::string source_id(const NetworkModel &model, int id) {
    for (const auto &[item, components] : model.item_components)
        if (item.starts_with("DUCT-") &&
            std::find(components.begin(), components.end(), id) != components.end())
            return item;
    return {};
}
} // namespace dsd::application::reports::detail
