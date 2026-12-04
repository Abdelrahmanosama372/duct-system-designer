#include "application/network_input_resolver.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace dsd::application {
std::optional<double> positive_metadata_value(const Metadata &values, const char *key) {
    const auto found = values.find(key);
    if (found == values.end())
        return {};
    try {
        std::size_t used = 0;
        const double value = std::stod(found->second, &used);
        if (std::isfinite(value) && value > 0 &&
            found->second.find_first_not_of(" \t\r\n", used) == std::string::npos)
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
AnalysisDuctDimensions
NetworkInputResolver::resolve_dimensions(const DuctInfo &duct, const sizing::DuctSizer &sizer,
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
