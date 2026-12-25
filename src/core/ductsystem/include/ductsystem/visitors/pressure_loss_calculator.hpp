#pragma once
#include "ductsystem/visitors/sheet_metal_component_const_visitor.hpp"
#include "pressureloss/calculation_strategy.hpp"
#include <map>
#include <set>
namespace dsd::ductsystem {
class PressureLossCalculatorVisitor final : public SheetMetalComponentConstVisitor {
  public:
    PressureLossCalculatorVisitor(const DuctSystem &system,
                                  const pressureloss::PressureLossTablesManager &tables,
                                  pressureloss::AirProperties air,
                                  pressureloss::PressureLossTableOverrides overrides = {});
    void calculate();
    const std::map<int, std::vector<pressureloss::ComponentPressureLoss>> &results() const {
        return results_;
    }

    void visit_rectangular_damper(const RectangularDamper &) override;
    void visit_rectangular_duct(const RectangularDuct &) override;
    void visit_rectangular_elbow(const RectangularElbow &) override;
    void visit_rectangular_reducer(const RectangularReducer &) override;
    void visit_rectangular_shoetakeoff(const RectangularShoeTakeoff &) override;
    void visit_rectangular_endcap(const RectangularEndcap &) override;

  private:
    pressureloss::PressureLossCalculationContext context_;
    pressureloss::DuctPressureLossCalculationStrategy duct_;
    pressureloss::ElbowPressureLossCalculationStrategy elbow_;
    pressureloss::ReducerPressureLossCalculationStrategy reducer_;
    pressureloss::ShoeTakeoffPressureLossCalculationStrategy shoe_;
    std::map<int, const SheetMetalNode *> nodes_;
    std::set<int> zero_;
    std::map<int, std::vector<pressureloss::ComponentPressureLoss>> results_;
    void delegate(int id, const pressureloss::PressureLossCalculationStrategy &strategy,
                  pressureloss::FlowPath path);
};
} // namespace dsd::ductsystem
