#pragma once
#include "application/multi_level_drawing.hpp"
#include "application/network_3d_generator.hpp"
#include "geometry/section_volume.hpp"

namespace dsd::application {
struct SectionDefinition {
    geometry::Point3D first, second;
    double depth;
    bool reverse = false;
};

struct SectionPlan {
    geometry::SectionVolume volume;
    std::optional<LevelBoundary> level;
    std::optional<BuildingLevel> above;
};

std::wstring normalize_section_name(std::wstring name);
SectionPlan plan_section(const SectionDefinition &definition, const std::vector<LevelBoundary> &boundaries,
                         const std::vector<BuildingLevel> &levels);
std::vector<Model3DSolid> prepare_section_solids(const RegisteredNetwork &record, const SectionPlan &plan);
} // namespace dsd::application
