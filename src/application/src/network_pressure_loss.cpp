#include "application/application.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/visitors/pressure_loss_calculator.hpp"
#include <algorithm>
namespace dsd::application {
std::map<int, std::string> network_route_endpoints(const NetworkModel &model) {
    std::map<int, std::string> endpoints;
    const auto nodes = model.system->preorder_traversal();
    for (const auto &terminal : model.topology.air_terminals) {
        const auto &ids = model.item_components.at(terminal.block.id);
        std::optional<int> endpoint;
        for (const auto *node : nodes) {
            if (!node->children().empty() ||
                dynamic_cast<const ductsystem::RectangularEndcap *>(&node->component()))
                continue;
            const int component = node->component().id;
            if (std::find(ids.begin(), ids.end(), component) == ids.end())
                continue;
            if (endpoint)
                throw std::invalid_argument(terminal.block.id +
                                            ": ambiguous terminal neck endpoint");
            endpoint = component;
        }
        if (!endpoint || !endpoints.emplace(*endpoint, terminal.block.id).second)
            throw std::invalid_argument(terminal.block.id +
                                        ": terminal neck endpoint is missing or shared");
    }
    // Manual networks may end at a duct without a modelled air terminal.
    for (std::size_t index=0;index<model.topology.ducts.size();++index) {
        const auto& duct=model.topology.ducts[index];
        if (!duct.children.empty())
            continue;
        const bool has_terminal = std::any_of(
            model.topology.air_terminals.begin(), model.topology.air_terminals.end(),
            [&](const auto &terminal) {
                return terminal.at_duct_end &&
                       terminal.upstream_duct == index;
            });
        if (!has_terminal)
            endpoints.emplace(duct.component_id, duct.id);
    }
    return endpoints;
}
NetworkPressureLossResult DsdApplication::calculate_network_pressure_loss(
    const std::string &id, const pressureloss::PressureLossTablesManager &tables,
    pressureloss::PressureLossTableOverrides overrides) const {
    const auto &record = registered_network_record(id);
    if (!record.consistent())
        throw std::invalid_argument("Network has missing source entities");
    if (!record.model || !record.model->system)
        throw std::invalid_argument("Register the network to construct its pressure-loss model");
    const auto &model = *record.model;
    const auto &sizing = record.network.sizing;
    const auto endpoints = network_route_endpoints(model);
    ductsystem::PressureLossCalculatorVisitor visitor{
        *model.system,
        tables,
        {sizing.air_density_kg_m3, sizing.dynamic_viscosity_pa_s, sizing.roughness_mm / 1000},
        std::move(overrides)};
    visitor.calculate();
    return {id, record.revision, record.model_revision,
            pressureloss::PressureLossTree::build(model.system, visitor.results(), endpoints)};
}
} // namespace dsd::application
