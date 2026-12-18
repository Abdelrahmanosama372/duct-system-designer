#pragma once
#include "application/registered_network.hpp"

namespace dsd::application {
class NetworkGeometryGenerator {
public:
    [[nodiscard]] NetworkGenerationResult generate(const DuctNetwork &network,
                                                   const ductsystem::FittingSizingConfig &fittings) const;

    [[nodiscard]] NetworkGenerationResult project(const std::string &id,
                                                  std::shared_ptr<const NetworkModel> model) const;
};
} // namespace dsd::application
