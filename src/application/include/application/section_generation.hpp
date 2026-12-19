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

// Pending edits are independent of the last successfully generated DWG.
class SectionRegionState {
    SectionDefinition generated_, current_;

public:
    explicit SectionRegionState(SectionDefinition generated) : generated_(generated), current_(generated) {
    }

    const SectionDefinition &current() const {
        return current_;
    }

    const SectionDefinition &generated_definition() const {
        return generated_;
    }

    void edit(SectionDefinition value) {
        current_ = value;
    }

    void generated() {
        generated_ = current_;
    }

    bool needs_regeneration() const;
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
