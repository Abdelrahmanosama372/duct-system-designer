#pragma once
#include "application/network_model.hpp"
#include "pressureloss/pressure_loss_tables_manager.hpp"

namespace dsd::application {
// Operates on a newly built, sized model. No source entities are changed.
class AutomaticDamperAssigner {
public:
    void assign(ductsystem::DuctSystem &system, NetworkModel &model, const DuctNetwork &network,
                const pressureloss::PressureLossTablesManager *tables = nullptr) const;
};
} // namespace dsd::application
