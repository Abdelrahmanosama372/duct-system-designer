#pragma once
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace dsd::ductsystem {
// Physical model coordinates in mm/radians. CAD geometry remains entirely in XY.
struct ElevationProfile {
    double inlet_cod_mm, outlet_cod_mm, inlet_pitch, outlet_pitch;
    ElevationProfile(double inlet = 0, double outlet = 0, double entry_pitch = 0,
                     double exit_pitch = 0)
        : inlet_cod_mm(inlet), outlet_cod_mm(outlet), inlet_pitch(entry_pitch),
          outlet_pitch(exit_pitch) {
        if (!std::isfinite(inlet) || !std::isfinite(outlet) || !std::isfinite(entry_pitch) ||
            !std::isfinite(exit_pitch) || std::abs(entry_pitch) > std::numbers::pi / 2 + 1e-10 ||
            std::abs(exit_pitch) > std::numbers::pi / 2 + 1e-10)
            throw std::invalid_argument("Invalid component elevation profile");
    }
};
} // namespace dsd::ductsystem
