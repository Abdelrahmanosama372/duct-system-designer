#pragma once
#include "application/duct_network.hpp"

namespace dsd::application {
struct NetworkSelectionGroup {
    NetworkItemType type;
    std::vector<std::string> visualization_ids;
    std::vector<std::string> item_ids;
};

// The anchor comes first so the existing Properties editor keeps its values.
// Duct groups contain reconstructed horizontal segments, excluding riser symbols.
NetworkSelectionGroup select_visualizations_on_level(const DuctNetwork &network,
                                                     const std::string &anchor_visualization_id);
} // namespace dsd::application
