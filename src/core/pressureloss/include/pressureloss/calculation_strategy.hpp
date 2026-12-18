#pragma once
#include "ductsystem/duct_system.hpp"
#include "pressureloss/pressure_loss_result.hpp"
#include "pressureloss/pressure_loss_tables_manager.hpp"

namespace dsd::pressureloss {
struct PressureLossCalculationContext {
    const ductsystem::DuctSystem &system;
    const PressureLossTablesManager &tables;
    AirProperties air;
    PressureLossTableOverrides table_overrides;
    const ductsystem::SheetMetalNode *upstream_duct(const ductsystem::SheetMetalNode &node) const;
    const ductsystem::SheetMetalNode *straight_continuation(const ductsystem::SheetMetalNode &duct) const;
    const ductsystem::SheetMetalNode *first_duct(const ductsystem::SheetMetalNode &node) const;
    FlowSection section(const ductsystem::SheetMetalComponent &component) const;
    double lookup(ComponentType type, const std::string &role, const PressureLossComponentInfo &info,
                  std::vector<TableCoefficient> &coefficients) const;
};

class PressureLossCalculationStrategy {
public:
    virtual ~PressureLossCalculationStrategy() = default;
    virtual std::vector<ComponentPressureLoss> calculate(const ductsystem::SheetMetalNode &node,
                                                         const PressureLossCalculationContext &context) const = 0;
};

class DuctPressureLossCalculationStrategy final : public PressureLossCalculationStrategy {
public:
    std::vector<ComponentPressureLoss> calculate(const ductsystem::SheetMetalNode &,
                                                 const PressureLossCalculationContext &) const override;
};

class ElbowPressureLossCalculationStrategy final : public PressureLossCalculationStrategy {
public:
    std::vector<ComponentPressureLoss> calculate(const ductsystem::SheetMetalNode &,
                                                 const PressureLossCalculationContext &) const override;
};

class ReducerPressureLossCalculationStrategy final : public PressureLossCalculationStrategy {
public:
    std::vector<ComponentPressureLoss> calculate(const ductsystem::SheetMetalNode &,
                                                 const PressureLossCalculationContext &) const override;
};

class ShoeTakeoffPressureLossCalculationStrategy final : public PressureLossCalculationStrategy {
public:
    std::vector<ComponentPressureLoss> calculate(const ductsystem::SheetMetalNode &,
                                                 const PressureLossCalculationContext &) const override;
};
} // namespace dsd::pressureloss
