#pragma once
#include "application/duct_system_builder.hpp"
#include "application/network_model.hpp"
#include "ductsystem/duct_system_sizer.hpp"

namespace dsd::pressureloss {
class PressureLossTablesManager;
}
namespace dsd::application {
class NetworkModelBuilder {
  public:
      NetworkModel build(const DuctNetwork &network, const ductsystem::FittingSizingConfig &fittings,
                         const pressureloss::PressureLossTablesManager *tables = nullptr) const;

  private:
    TopologyAnalyzer topology_analyzer_;
    DuctSystemBuilder system_builder_;
    ductsystem::DuctSystemSizer system_sizer_;
};
} // namespace dsd::application
