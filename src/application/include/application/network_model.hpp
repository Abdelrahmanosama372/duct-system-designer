#pragma once
#include "application/network_topology_analyzer.hpp"
#include "ductsystem/duct_system.hpp"
#include "geometry/geometric_representation.hpp"
#include "geometry/spatial_placement.hpp"
namespace dsd::application {
struct NetworkModel {
    std::shared_ptr<const ductsystem::DuctSystem> system;
    NetworkTopology topology;
    geometry::GeometryRepresentations plan_geometry; // Plan definitions; no drawing entities.
    std::map<std::string, std::vector<int>> item_components;
    geometry::SpatialPlacements placements;
    std::optional<NetworkDamperConfiguration> damper_configuration;
    std::optional<std::string> damper_reference_terminal;
    bool matches_fittings(const ductsystem::FittingSizingConfig &fittings) const {
        if (!system)
            return false;
        const auto &current = system->config().fittings;
        return current.takeoff_length == fittings.takeoff_length &&
               current.reducer_length == fittings.reducer_length &&
               current.elbow_inside_radius_ratio == fittings.elbow_inside_radius_ratio;
    }
};
} // namespace dsd::application
