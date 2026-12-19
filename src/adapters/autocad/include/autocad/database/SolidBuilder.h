#pragma once
#include "geometry/solid_representation.hpp"
#include <memory>

class AcDb3dSolid;

namespace Autocad {
// Returns an owned, non-database-resident solid in millimetres.
std::unique_ptr<AcDb3dSolid> BuildSolid(const dsd::geometry::SolidDefinition &definition);
} // namespace Autocad
