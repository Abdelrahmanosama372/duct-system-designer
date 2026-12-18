#pragma once
#include "application/duct_network.hpp"

namespace dsd::application {
// Display demand at a connection: its local horizontal subnetwork plus levels below.
// This summary does not replace the physical airflow in the adjacent vertical spans.
std::map<std::string, std::optional<double>> riser_connection_flows(const DuctNetwork &network);
} // namespace dsd::application
