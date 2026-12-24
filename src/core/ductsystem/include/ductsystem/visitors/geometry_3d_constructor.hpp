#pragma once
#include "ductsystem/duct_system.hpp"
#include "ductsystem/visitors/sheet_metal_component_const_visitor.hpp"
#include "geometry/solid_representation.hpp"

namespace dsd::ductsystem {
class Geometry3DConstructorVisitor final : public SheetMetalComponentConstVisitor {
  public:
    Geometry3DConstructorVisitor(const DuctSystem &system,
                                 const geometry::SpatialPlacements &placements);
    void construct();
    const std::vector<geometry::SolidRepresentation> &representations() const { return solids_;
    }

    void visit_rectangular_damper(const RectangularDamper &) override;
    void visit_rectangular_duct(const RectangularDuct &) override;
    void visit_rectangular_elbow(const RectangularElbow &) override;
    void visit_rectangular_shoetakeoff(const RectangularShoeTakeoff &) override;
    void visit_rectangular_reducer(const RectangularReducer &) override;
    void visit_rectangular_endcap(const RectangularEndcap &) override;

  private:
    const DuctSystem &system_;
    const geometry::SpatialPlacements &placements_;
    std::vector<geometry::SolidRepresentation> solids_;
};
} // namespace dsd::ductsystem
