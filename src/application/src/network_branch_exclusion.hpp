#pragma once
#include "application/duct_network.hpp"

namespace dsd::application::detail {
void prune_excluded_equipment(DuctNetwork &network);
void prune_network_sources(DuctNetwork &network);
} // namespace dsd::application::detail
