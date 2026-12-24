#pragma once
#include "application/network_model.hpp"

namespace dsd::pressureloss {
class PressureLossTablesManager;
}
namespace dsd::application {
class MultiLevelNetworkModelBuilder {
  public:
      NetworkModel build(const DuctNetwork &network, const ductsystem::FittingSizingConfig &fittings,
                         const pressureloss::PressureLossTablesManager *tables = nullptr) const;
};
} // namespace dsd::application
