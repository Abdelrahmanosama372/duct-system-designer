#include "ductsystem/visitors/sheet_metal_component_visitor.hpp"
#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "ductsystem/models/rectangular/rectangular_elbow.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_reducer.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include "ductsystem/visitors/sheet_metal_component_const_visitor.hpp"
#include <stdexcept>

namespace dsd::ductsystem {

void SheetMetalComponentVisitor::visit(SheetMetalComponent& component) {
    component.accept(*this);
}

void SheetMetalComponent::accept(SheetMetalComponentVisitor&) {
    throw std::invalid_argument("Unsupported sheet-metal component");
}

void SheetMetalComponentVisitor::visit_rectangular_damper(RectangularDamper &) {
    throw std::invalid_argument("Damper operation is not supported by this visitor");
}

void SheetMetalComponentConstVisitor::visit_rectangular_damper(const RectangularDamper &) {
    throw std::invalid_argument("Damper operation is not supported by this visitor");
}

void RectangularDamper::accept(SheetMetalComponentVisitor &visitor) {
    visitor.visit_rectangular_damper(*this);
}

void RectangularDamper::accept(SheetMetalComponentConstVisitor &visitor) const {
    visitor.visit_rectangular_damper(*this);
}

void RectangularDuct::accept(SheetMetalComponentVisitor& visitor) {
    visitor.visit_rectangular_duct(*this);
}
void RectangularElbow::accept(SheetMetalComponentVisitor& visitor) {
    visitor.visit_rectangular_elbow(*this);
}
void RectangularShoeTakeoff::accept(SheetMetalComponentVisitor& visitor) {
    visitor.visit_rectangular_shoetakeoff(*this);
}
void RectangularReducer::accept(SheetMetalComponentVisitor& visitor) {
    visitor.visit_rectangular_reducer(*this);
}
void RectangularEndcap::accept(SheetMetalComponentVisitor& visitor) {
    visitor.visit_rectangular_endcap(*this);
}

void SheetMetalComponent::accept(SheetMetalComponentConstVisitor &) const {
    throw std::invalid_argument("Unsupported sheet-metal component");
}
void RectangularDuct::accept(SheetMetalComponentConstVisitor &visitor) const {
    visitor.visit_rectangular_duct(*this);
}
void RectangularElbow::accept(SheetMetalComponentConstVisitor &visitor) const {
    visitor.visit_rectangular_elbow(*this);
}
void RectangularShoeTakeoff::accept(SheetMetalComponentConstVisitor &visitor) const {
    visitor.visit_rectangular_shoetakeoff(*this);
}
void RectangularReducer::accept(SheetMetalComponentConstVisitor &visitor) const {
    visitor.visit_rectangular_reducer(*this);
}
void RectangularEndcap::accept(SheetMetalComponentConstVisitor &visitor) const {
    visitor.visit_rectangular_endcap(*this);
}
} // namespace dsd::ductsystem
