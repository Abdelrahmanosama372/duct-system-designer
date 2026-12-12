#pragma once
#include "application/network_topology_analyzer.hpp"
namespace dsd::application {
class MultiLevelTopologyAnalyzer {
public:
    NetworkTopology analyze(const DuctNetwork& network,
                            TopologyLoopPolicy policy=TopologyLoopPolicy::Reject) const;
};
} // namespace dsd::application
