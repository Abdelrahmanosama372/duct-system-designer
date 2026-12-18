#include "application/network_geometry_generator.hpp"
#include "application/network_model_builder.hpp"

namespace dsd::application {
NetworkGenerationResult NetworkGeometryGenerator::generate(const DuctNetwork &network,
                                                           const ductsystem::FittingSizingConfig &fittings) const {
    return project(network.id, std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(network, fittings)));
}

NetworkGenerationResult NetworkGeometryGenerator::project(const std::string &id,
                                                          std::shared_ptr<const NetworkModel> model) const {
    if (!model || !model->system)
        throw std::invalid_argument("Network model is missing");
    NetworkGenerationResult result;
    result.network_id = id;
    result.model = std::move(model);
    result.system = result.model->system;
    result.topology = result.model->topology;
    result.geometry = result.model->plan_geometry;
    result.item_components = result.model->item_components;
    return result;
}
} // namespace dsd::application
