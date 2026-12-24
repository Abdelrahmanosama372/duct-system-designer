#include "application/visualization_text_factory.hpp"
#include "application/network_input_resolver.hpp"
#include "application/riser_symbol_factory.hpp"
#include "network_geometry.hpp"

namespace dsd::application {
namespace {
std::string value(const Metadata &metadata, const char *key, const char *fallback) {
    const auto item = metadata.find(key);
    return item == metadata.end() ? fallback : item->second;
}

std::vector<std::string> text_lines(const Metadata &metadata, NetworkItemType type,
                                    const VisualizationTextFields &fields) {
    std::vector<std::string> lines;
    if (fields.flow) {
        const auto flow = value(metadata, "flow", "0");
        lines.push_back(flow == "Unresolved" ? flow : flow + " cfm");
    }
    if (fields.dimensions) {
        const auto fallback = type == NetworkItemType::AirTerminal ? "none" : "AC";
        lines.push_back(value(metadata, "width", fallback) + " x " + value(metadata, "height", fallback));
    }
    if (fields.bod)
        lines.push_back("BOD 0");
    return lines;
}

const VisualizationRectangle &rectangle_for(const std::vector<VisualizationRectangle> &rectangles,
                                            const std::string &item_id) {
    const auto found = std::find_if(rectangles.begin(), rectangles.end(),
                                    [&](const auto &rectangle) { return rectangle.item_id == item_id; });
    if (found == rectangles.end())
        throw std::invalid_argument("Visualization rectangle is missing for " + item_id);
    return *found;
}

VisualizationText layout(const DuctNetwork &network, const VisualizationRectangle &rectangle, double rotation,
                         std::vector<std::string> lines) {
    if (!std::isfinite(rotation))
        throw std::invalid_argument("Visualization rotation must be finite");
    geometry::Point center;
    for (const auto &corner : rectangle.corners) {
        center.x += corner.x / 4;
        center.y += corner.y / 4;
    }
    const double nx = -std::sin(rotation), ny = std::cos(rotation);
    double extent = 0;
    for (const auto &corner : rectangle.corners)
        extent = std::max(extent, (corner.x - center.x) * nx + (corner.y - center.y) * ny);
    const double offset = extent + network.options.visualization_text_offset_mm;
    return {network.id + ":TEXT:" + rectangle.item_id,
            rectangle.item_id,
            rectangle.type,
            {center.x + nx * offset, center.y + ny * offset},
            rotation,
            network.options.visualization_text_height_mm,
            std::move(lines)};
}
} // namespace

std::vector<VisualizationText> VisualizationTextFactory::create(const DuctNetwork &network,
                                                                const VisualizationTextFields &fields) const {
    detail::validate(network.options);
    std::vector<VisualizationText> result;
    if (!fields.flow && !fields.dimensions && !fields.bod)
        return result;
    const auto flows = resolve_network_flows(network);
    for (const auto &segment : network.segmented_lines_infos) {
        if (!flows.ducts.contains(segment.id))
            continue;
        const auto &rectangle = rectangle_for(network.segmented_lines_vis_rectangles, segment.id);
        const double rotation = std::atan2(segment.raw_line.end.y - segment.raw_line.start.y,
                                           segment.raw_line.end.x - segment.raw_line.start.x);
        auto metadata = segment.metadata;
        if (fields.flow && network.flow_source == NetworkFlowSource::AirTerminals)
            metadata["flow"] = network_flow_text(flows.ducts.at(segment.id));
        result.push_back(layout(network, rectangle, rotation, text_lines(metadata, NetworkItemType::Segment, fields)));
    }
    if (network.multi_level)
        for (const auto &riser : network.multi_level->risers)
            for (const auto &connection : riser.connections) {
                const auto *span = connection_span(riser, connection.id);
                if (!span)
                    continue;
                const auto visual_id = network.id + "-VIS-" + connection.id;
                const auto found = std::find_if(network.segmented_lines_vis_rectangles.begin(),
                                                network.segmented_lines_vis_rectangles.end(),
                                                [&](const auto &r) { return r.id == visual_id; });
                if (found == network.segmented_lines_vis_rectangles.end())
                    continue;
                auto metadata = span->inputs;
                if (fields.flow && network.flow_source == NetworkFlowSource::AirTerminals)
                    metadata["flow"] = network_flow_text(flows.ducts.at(span->id));
                const auto a = found->corners[0], b = found->corners[1];
                auto text = layout(network, *found, std::atan2(b.y - a.y, b.x - a.x),
                                   text_lines(metadata, NetworkItemType::Segment, fields));
                text.id += ":" + connection.id;
                result.push_back(std::move(text));
            }
    for (const auto &terminal : network.air_terminal_blocks_infos) {
        const auto &rectangle = rectangle_for(network.air_terminals_blocks_vis_rectangles, terminal.id);
        result.push_back(layout(network, rectangle, terminal.raw_block.rotation,
                                text_lines(terminal.metadata, NetworkItemType::AirTerminal, fields)));
    }
    return result;
}
} // namespace dsd::application
