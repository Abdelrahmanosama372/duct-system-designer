#pragma once
#include "application/network_3d_generator.hpp"
#include "geometry/section_volume.hpp"
#include <memory>

class AcDbEntity;

namespace Autocad {
struct SectionCurve {
    std::unique_ptr<AcDbEntity> entity;
    std::wstring layer;
    short color;
    bool hidden;
};

struct SectionProjection {
    std::vector<SectionCurve> curves;
    std::size_t retained_solids = 0;
    int visible = 0, hidden = 0, suppressed = 0;
};

SectionProjection ProjectSection(const std::vector<dsd::application::Model3DSolid> &solids,
                                 const dsd::geometry::SectionVolume &volume);
} // namespace Autocad
