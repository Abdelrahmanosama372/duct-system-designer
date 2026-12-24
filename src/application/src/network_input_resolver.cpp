#include "application/network_input_resolver.hpp"
#include "application/network_duct_metadata.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace dsd::application {
std::optional<double> positive_metadata_value(const Metadata &values, const char *key) {
    const auto found = values.find(key);
    if (found == values.end())
        return {};
    try {
        std::size_t used = 0;
        const double value = std::stod(found->second, &used);
        if (std::isfinite(value) && value > 0 && found->second.find_first_not_of(" \t\r\n", used) == std::string::npos)
            return value;
    } catch (const std::exception &) {
    }
    return {};
}

bool NetworkInputResolver::resolve_terminal_flows(NetworkTopology &topology) const {
    if (topology.air_terminals.empty())
        return false;
    std::vector<double> flows(topology.ducts.size());
    std::vector<bool> covered(topology.ducts.size());
    for (const auto &terminal : topology.air_terminals) {
        const auto flow = positive_metadata_value(terminal.block.metadata, "flow");
        if (!flow || terminal.upstream_duct >= flows.size())
            return false;
        flows[terminal.upstream_duct] += *flow;
        if (terminal.at_duct_end)
            covered[terminal.upstream_duct] = true;
    }
    for (std::size_t i = topology.ducts.size(); i-- > 0;) {
        const auto &duct = topology.ducts[i];
        if (duct.children.empty() && !covered[i])
            return false;
        if (!std::isfinite(flows[i]) || flows[i] <= 0)
            return false;
        if (duct.parent)
            flows.at(*duct.parent) += flows[i];
    }
    for (std::size_t i = 0; i < flows.size(); ++i)
        topology.ducts[i].flow = flows[i];
    return true;
}

bool NetworkInputResolver::resolve_flows(const DuctNetwork &network, NetworkTopology &topology) const {
    switch (network.flow_source) {
    case NetworkFlowSource::ManualDuctFlows: {
        for (auto &duct : topology.ducts)
            duct.flow = positive_metadata_value(duct_metadata(network, duct.id), "flow").value_or(0);
        return true;
    }
    case NetworkFlowSource::AirTerminals:
        for (auto &duct : topology.ducts)
            duct.flow = 0;
        return resolve_terminal_flows(topology);
    }
    throw std::invalid_argument("Unsupported network flow source");
}

bool NetworkFlowValues::complete() const {
    return !ducts.empty() &&
           std::all_of(ducts.begin(), ducts.end(), [](const auto &item) { return item.second.has_value(); });
}

NetworkFlowValues resolve_network_flows(const DuctNetwork &network) {
    NetworkFlowValues result;
    for (const auto &segment : network.segmented_lines_infos) {
        result.ducts.emplace(segment.id,
                             network.flow_source == NetworkFlowSource::ManualDuctFlows
                                 ? std::optional<double>{positive_metadata_value(segment.metadata, "flow").value_or(0)}
                                 : std::nullopt);
    }
    if (network.multi_level)
        for (const auto &riser : network.multi_level->risers)
            for (const auto &span : riser.spans)
                result.ducts.emplace(
                    span.id, network.flow_source == NetworkFlowSource::ManualDuctFlows
                                 ? std::optional<double>{positive_metadata_value(span.inputs, "flow").value_or(0)}
                                 : std::nullopt);
    if (network.flow_source == NetworkFlowSource::ManualDuctFlows) {
        if (const auto root = result.ducts.find(network.network_ids_tree.root_id); root != result.ducts.end())
            result.root = root->second;
        try {
            // A picked polyline may be entered from its final free endpoint.
            const auto topology = TopologyAnalyzer{}.analyze(network);
            for (const auto &item : topology.exclusions)
                result.ducts.erase(item.item_id);
            result.root = result.ducts.at(topology.ducts.front().id);
        } catch (const std::invalid_argument &) {
        }
        return result;
    }
    if (network.flow_source != NetworkFlowSource::AirTerminals)
        throw std::invalid_argument("Unsupported network flow source");
    try {
        auto topology = TopologyAnalyzer{}.analyze(network);
        for (const auto &item : topology.exclusions)
            result.ducts.erase(item.item_id);
        if (!NetworkInputResolver{}.resolve_flows(network, topology))
            return result;
        for (const auto &duct : topology.ducts)
            result.ducts.at(duct.id) = duct.flow;
        result.root = topology.ducts.front().flow;
    } catch (const std::invalid_argument &) {
        // An incomplete or invalid draft has no authoritative calculated flow.
    }
    return result;
}

std::string network_flow_text(std::optional<double> flow) {
    if (!flow)
        return "Unresolved";
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(12) << *flow;
    return text.str();
}

void set_network_flow_source(DuctNetwork &network, NetworkFlowSource source, bool copy_calculated_flows) {
    if (source != NetworkFlowSource::AirTerminals && source != NetworkFlowSource::ManualDuctFlows)
        throw std::invalid_argument("Unsupported network flow source");
    if (source == network.flow_source)
        return;
    if (source == NetworkFlowSource::ManualDuctFlows && copy_calculated_flows) {
        const auto flows = resolve_network_flows(network);
        if (!flows.complete())
            throw std::invalid_argument("Terminal-derived flows must be resolved before copying");
        auto updated = network;
        for (auto &segment : updated.segmented_lines_infos)
            if (const auto found = flows.ducts.find(segment.id); found != flows.ducts.end())
                segment.metadata["flow"] = network_flow_text(found->second);
        if (updated.multi_level)
            for (auto &riser : updated.multi_level->risers)
                for (auto &span : riser.spans)
                    span.inputs["flow"] = network_flow_text(flows.ducts.at(span.id));
        for (auto &rectangle : updated.segmented_lines_vis_rectangles)
            if (const auto found = flows.ducts.find(rectangle.item_id); found != flows.ducts.end())
                rectangle.metadata["flow"] = network_flow_text(found->second);
        updated.flow_source = source;
        network = std::move(updated);
    } else
        network.flow_source = source;
}

AnalysisDuctDimensions NetworkInputResolver::resolve_dimensions(const DuctInfo &duct, const sizing::DuctSizer &sizer,
                                                                std::optional<double> parent_width) const {
    if (duct.width && duct.height)
        return {*duct.width, *duct.height};
    if (duct.flow <= 0)
        throw std::invalid_argument("Provide positive flow or both positive width and height");
    const auto sized = sizer.size_duct(sizing::SizingContext{duct.flow, parent_width});
    return {static_cast<double>(sized.width), static_cast<double>(sized.height)};
}

double NetworkInputResolver::cod_elevation(const Metadata &values, double height) const {
    const auto elevation = positive_metadata_value(values, "elevation");
    if (!elevation)
        throw std::invalid_argument("Provide a positive finite elevation in mm");
    const auto reference = values.find("elevation_reference");
    const auto mode = reference == values.end() ? "COD" : reference->second;
    if (mode != "BOD" && mode != "COD")
        throw std::invalid_argument("Elevation reference must be BOD or COD");
    const double cod = *elevation + (mode == "BOD" ? height / 2 : 0);
    if (!std::isfinite(cod))
        throw std::invalid_argument("Center-of-duct elevation exceeds the numeric range");
    return cod;
}
} // namespace dsd::application
