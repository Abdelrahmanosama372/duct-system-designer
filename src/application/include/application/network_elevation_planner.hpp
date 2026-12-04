#pragma once
#include "application/registered_network.hpp"
#include "geometry/placement_context.hpp"

namespace dsd::application {
struct NetworkElevationPlan {
    std::map<int, geometry::PlacementContext> contexts;
    std::map<int, std::string> owners;
};
class NetworkElevationPlanner {
  public:
    // Uses the flat layout to account for horizontal elbows, shoes, reducers and
    // terminal elbow footprints before allocating actual elevation transitions.
    NetworkElevationPlan plan(ductsystem::DuctSystem &system, NetworkTopology &topology,
                              const DuctNetwork &network,
                              const geometry::GeometryRepresentations &flat_geometry,
                              std::map<int, geometry::PlacementContext> flat_contexts) const;
};
} // namespace dsd::application
