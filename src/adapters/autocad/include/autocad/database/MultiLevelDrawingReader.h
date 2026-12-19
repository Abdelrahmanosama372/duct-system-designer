#pragma once
#include "application/multi_level_drawing.hpp"
class AcDbDatabase;

namespace Autocad {
class MultiLevelDrawingReader {
public:
    std::vector<dsd::application::LevelBoundary> ReadLevels(AcDbDatabase &database,
                                                            const std::vector<dsd::application::BuildingLevel> &levels,
                                                            double millimetres_per_unit,
                                                            bool allow_empty = false) const;
};
} // namespace Autocad
