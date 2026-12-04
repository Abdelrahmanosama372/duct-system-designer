#pragma once
#include "application/registered_network.hpp"
#include "geometry/solid_representation.hpp"

namespace dsd::application {
struct Model3DContent {
    bool ducts = true, fittings = true, air_terminals = true;
    bool any() const { return ducts || fittings || air_terminals; }
};
struct Model3DSolid {
    std::string network_id, item_id;
    int component_id;
    std::wstring layer;
    short color;
    bool white = false;
    geometry::SolidDefinition definition;
};
struct Model3DExport {
    std::vector<Model3DSolid> solids;
};
class Network3DGenerator {
  public:
    std::vector<Model3DSolid> generate(const RegisteredNetwork &network,
                                       const Model3DContent &content) const;
};
} // namespace dsd::application
