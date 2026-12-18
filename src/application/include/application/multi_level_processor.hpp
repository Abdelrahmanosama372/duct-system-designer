#pragma once
#include "application/multi_level_drawing.hpp"

namespace dsd::application {
class NetworkDiscovery;
class NetworkSegmentor;
class VisualizationRectangleFactory;

class MultiLevelNetworkProcessor {
public:
    MultiLevelNetworkProcessor(const NetworkDiscovery &discovery, const NetworkSegmentor &segmentor,
                               const VisualizationRectangleFactory &visuals)
        : discovery_(discovery), segmentor_(segmentor), visuals_(visuals) {
    }

    DuctNetwork prepare(DuctNetwork draft, const std::vector<geometry::Block> &blocks,
                        const std::vector<LevelBoundary> &boundaries) const;

private:
    const NetworkDiscovery &discovery_;
    const NetworkSegmentor &segmentor_;
    const VisualizationRectangleFactory &visuals_;
};
} // namespace dsd::application
