#pragma once
#include "application/duct_network.hpp"
#include <stdexcept>

namespace dsd::application {
// Horizontal segments and vertical spans share the same editable duct inputs.
template <class Network> decltype(auto) duct_metadata(Network &network, const std::string &id) {
    for (auto &segment : network.segmented_lines_infos)
        if (segment.id == id)
            return (segment.metadata);
    if (network.multi_level)
        for (auto &riser : network.multi_level->risers)
            for (auto &span : riser.spans)
                if (span.id == id)
                    return (span.inputs);
    throw std::invalid_argument(id + ": duct no longer belongs to this network");
}
} // namespace dsd::application
