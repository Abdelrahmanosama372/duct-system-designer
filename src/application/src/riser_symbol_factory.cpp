#include "application/riser_symbol_factory.hpp"
#include "application/multi_level_drawing.hpp"
#include <cmath>
#include <stdexcept>
namespace dsd::application {
const RiserSpan *connection_span(const Riser &riser, const std::string &id) {
    for (const auto &span : riser.spans)
        if (span.lower_connection_id == id)
            return &span;
    for (const auto &span : riser.spans)
        if (span.upper_connection_id == id)
            return &span;
    return nullptr;
}
VisualizationRectangle RiserSymbolFactory::visualization(const std::string &network,
                                                         const RiserConnection &connection,
                                                         const RiserSpan &span, double width,
                                                         double height, std::optional<double> width_axis_angle) const {
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0)
        throw std::invalid_argument("Riser symbols require positive dimensions");
    const auto center = rectangle_center(connection.indicator_outline);
    const auto a = connection.indicator_outline[0], b = connection.indicator_outline[1];
    const double angle = width_axis_angle.value_or(std::atan2(b.y - a.y, b.x - a.x));
    geometry::Transform2D transform{center, angle};
    return {network + "-VIS-" + connection.id,
            span.id,
            NetworkItemType::Segment,
            {{transform.apply({-width / 2, -height / 2}), transform.apply({width / 2, -height / 2}),
              transform.apply({width / 2, height / 2}), transform.apply({-width / 2, height / 2})}},
            span.inputs};
}
geometry::GeometricRepresentation
RiserSymbolFactory::plan(int id, const VisualizationRectangle &rectangle) const {
    geometry::GeometricRepresentation result{id, {}, {}};
    for (std::size_t i = 0; i < 4; ++i)
        result.primitives.push_back(
            geometry::Line{rectangle.corners[i], rectangle.corners[(i + 1) % 4]});
    result.primitives.push_back(geometry::Line{rectangle.corners[0], rectangle.corners[2]});
    result.primitives.push_back(geometry::Line{rectangle.corners[1], rectangle.corners[3]});
    return result;
}
} // namespace dsd::application
