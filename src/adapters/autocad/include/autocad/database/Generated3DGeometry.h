#pragma once
#include "application/network_3d_generator.hpp"
#include "autocad/ui/platform/Mfc.h"

namespace Autocad::Generated3DGeometry {
// Builds every solid in an isolated database, then opens an unsaved drawing
// from it.
void Export(const dsd::application::Model3DExport &model, HWND notificationWindow);
} // namespace Autocad::Generated3DGeometry
