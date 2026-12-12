#pragma once
#include "application/network_model.hpp"
namespace dsd::application {
class MultiLevelNetworkModelBuilder {
  public:
    NetworkModel build(const DuctNetwork &network,
                       const ductsystem::FittingSizingConfig &fittings) const;
};
} // namespace dsd::application
