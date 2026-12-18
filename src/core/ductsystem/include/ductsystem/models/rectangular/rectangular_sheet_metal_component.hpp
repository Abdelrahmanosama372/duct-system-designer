#pragma once

#include "ductsystem/elevation_profile.hpp"
#include "ductsystem/models/sheet_metal_component.hpp"
#include <optional>

namespace dsd::ductsystem {

struct RectangularSheetMetalComponent : SheetMetalComponent {
    std::optional<double> width;  // mm
    std::optional<double> height; // mm
    std::optional<ElevationProfile> elevation;
    bool plan_visible = true; // False for model-only terminal ducts, reducers and downward shoes.

    RectangularSheetMetalComponent(int id, double flow, PressureLevel pressure_level, Material material,
                                   std::optional<double> width = std::nullopt,
                                   std::optional<double> height = std::nullopt);
};

} // namespace dsd::ductsystem
