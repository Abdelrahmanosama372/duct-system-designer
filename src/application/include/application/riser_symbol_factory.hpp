#pragma once
#include "application/duct_network.hpp"
#include "geometry/geometric_representation.hpp"
namespace dsd::application {
// At intermediate levels the symbol and Properties refer to the incoming span.
const RiserSpan *connection_span(const Riser &riser, const std::string &connection_id);
class RiserSymbolFactory {
  public:
    VisualizationRectangle visualization(const std::string &network_id,
                                         const RiserConnection &connection, const RiserSpan &span,
                                         double width, double height, std::optional<double> width_axis_angle = {}) const;
    geometry::GeometricRepresentation plan(int component_id,
                                           const VisualizationRectangle &rectangle) const;
};
} // namespace dsd::application
