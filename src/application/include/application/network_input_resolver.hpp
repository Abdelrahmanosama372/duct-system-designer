#pragma once
#include "application/network_topology_analyzer.hpp"
#include "sizing/duct_sizer.hpp"

namespace dsd::application {
std::optional<double> positive_metadata_value(const Metadata &values, const char *key);
struct AnalysisDuctDimensions {
    double width, height;
};
class NetworkInputResolver {
  public:
    // Returns false without changing the topology unless every outlet is covered and
    // every terminal has positive flow. Includes inline terminals in upstream sums.
    bool resolve_terminal_flows(NetworkTopology &topology) const;
    bool resolve_flows(const DuctNetwork &network, NetworkTopology &topology) const;
    AnalysisDuctDimensions resolve_dimensions(const DuctInfo &duct, const sizing::DuctSizer &sizer,
                                              std::optional<double> parent_width = {}) const;
    double cod_elevation(const Metadata &values, double height) const;
};
// Calculated values are a view, separate from stored manual duct inputs.
struct NetworkFlowValues {
    std::map<std::string, std::optional<double>> ducts;
    std::optional<double> root;
    [[nodiscard]] bool complete() const;
};
[[nodiscard]] NetworkFlowValues resolve_network_flows(const DuctNetwork &network);
[[nodiscard]] std::string network_flow_text(std::optional<double> flow);
void set_network_flow_source(DuctNetwork &network, NetworkFlowSource source,
                             bool copy_calculated_flows = false);
} // namespace dsd::application
