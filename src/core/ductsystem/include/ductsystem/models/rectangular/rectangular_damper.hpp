#pragma once

#include "ductsystem/models/rectangular/rectangular_sheet_metal_component.hpp"

namespace dsd::ductsystem {

// Inline equipment. Placement and network ownership use the same component-ID
// maps and DuctSystem tree as ducts; no independent source entity is required.
struct RectangularDamper : RectangularSheetMetalComponent {
    DamperType type;
    double length; // Body length along the airflow axis, mm.

    RectangularDamper(int id, double flow, PressureLevel pressure_level, Material material, DamperType type,
                      double width, double height, double length = 150);
    void accept(SheetMetalComponentVisitor &visitor) override;
    void accept(SheetMetalComponentConstVisitor &visitor) const override;
};

} // namespace dsd::ductsystem
