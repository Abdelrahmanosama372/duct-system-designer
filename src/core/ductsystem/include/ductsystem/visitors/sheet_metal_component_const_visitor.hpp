#pragma once
namespace dsd::ductsystem {
struct RectangularDamper;
struct RectangularDuct;
struct RectangularElbow;
struct RectangularShoeTakeoff;
struct RectangularReducer;
struct RectangularEndcap;
class SheetMetalComponentConstVisitor {
  public:
    virtual ~SheetMetalComponentConstVisitor() = default;
    virtual void visit_rectangular_damper(const RectangularDamper &);
    virtual void visit_rectangular_duct(const RectangularDuct &) = 0;
    virtual void visit_rectangular_elbow(const RectangularElbow &) = 0;
    virtual void visit_rectangular_shoetakeoff(const RectangularShoeTakeoff &) = 0;
    virtual void visit_rectangular_reducer(const RectangularReducer &) = 0;
    virtual void visit_rectangular_endcap(const RectangularEndcap &) = 0;
};
} // namespace dsd::ductsystem
