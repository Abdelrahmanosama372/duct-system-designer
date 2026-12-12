#pragma once
#include "application/multi_level_drawing.hpp"
namespace dsd::application {
class DsdApplication;
class MultiLevelNetworkProcessor {
  public:
    DuctNetwork prepare(DuctNetwork draft, const std::vector<geometry::Block> &blocks,
                        const std::vector<LevelBoundary> &boundaries) const;
};
} // namespace dsd::application
