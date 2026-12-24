#include "application/multi_level_model_builder.hpp"
#include "application/automatic_damper_assigner.hpp"
#include "application/riser_symbol_factory.hpp"
#include "ductsystem/models/rectangular/rectangular_duct.hpp"
#include "multi_level_assembly.hpp"
namespace dsd::application {
NetworkModel MultiLevelNetworkModelBuilder::build(const DuctNetwork &network,
                                                  const ductsystem::FittingSizingConfig &fittings,
                                                  const pressureloss::PressureLossTablesManager *tables) const {
    auto a = detail::assemble_multi_level_floors(network, fittings);
    detail::connect_multi_level_risers(a);
    for (const auto &riser : network.multi_level->risers) {
        for (const auto &connection : riser.connections) {
            const auto *span = connection_span(riser, connection.id);
            if (!span)
                throw std::invalid_argument("Connection is missing a riser span");
            const auto &topology = a.inputs.topology;
            const auto found = std::find_if(topology.ducts.begin(), topology.ducts.end(),
                                            [&](const auto &d) { return d.id == span->id; });
            const auto index = static_cast<std::size_t>(found - topology.ducts.begin());
            const auto &duct =
                dynamic_cast<const ductsystem::RectangularDuct &>(a.ducts[index]->component());
            const auto& frame=a.model.placements.at(duct.id);
            const auto rectangle = RiserSymbolFactory{}.visualization(network.id, connection, *span,
                *duct.width, *duct.height,std::atan2(frame.width_axis.y,frame.width_axis.x));
            const auto symbol = RiserSymbolFactory{}.plan(duct.id, rectangle);
            auto &plan =
                a.model.plan_geometry
                    .try_emplace(duct.id, geometry::GeometricRepresentation{duct.id, {}, {}})
                    .first->second;
            plan.primitives.insert(plan.primitives.end(), symbol.primitives.begin(),
                                   symbol.primitives.end());
        }
    }
    auto system =
        std::make_shared<ductsystem::DuctSystem>(network.id, ductsystem::DuctFittingTree{a.ducts.front()}, *a.config);
    a.model.system = system;
    AutomaticDamperAssigner{}.assign(*system, a.model, network, tables);
    return std::move(a.model);
}
} // namespace dsd::application
