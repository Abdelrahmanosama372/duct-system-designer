#include "report_helpers.hpp"
namespace dsd::application::reports {
PressureLossReport2Data
PressureLossReport2Generator::generate(const NetworkModel &model,
                                       const NetworkPressureLossResult &calculation,
                                       ReportHeader header) const {
    if (header.system_type != NetworkSystemType::Supply)
        throw std::invalid_argument("Pressure Loss Report 2 supports supply systems only");
    if (&calculation.tree.system() != model.system.get())
        throw std::invalid_argument("Pressure-loss report requires the same model snapshot");
    auto routes = calculation.tree.terminal_routes();
    const auto maximum = calculation.tree.maximum_pressure_route();
    std::stable_sort(routes.begin(), routes.end(), [&](const auto &a, const auto &b) {
        return a.terminal_id == maximum.terminal_id && b.terminal_id != maximum.terminal_id;
    });
    PressureLossReport2Data result{std::move(header), {}};
    for (const auto &route : routes) {
        PressureLoss2Route out{route.terminal_id,
                               route.terminal_id == maximum.terminal_id,
                               route.pressure_loss_pa,
                               {}};
        std::string section;
        for (const auto index : route.node_indices) {
            const auto &loss = calculation.tree.nodes().at(index).loss;
            const auto &c = calculation.tree.component(loss.component_id);
            const auto &rectangle =
                dynamic_cast<const ductsystem::RectangularSheetMetalComponent &>(c);
            if (auto id = detail::source_id(model, c.id); !id.empty())
                section = std::move(id);
            double width = detail::dimension(rectangle.width),
                   height = detail::dimension(rectangle.height), length = 0, friction = 0;
            if (const auto *duct = dynamic_cast<const ductsystem::RectangularDuct *>(&c)) {
                length = detail::dimension(duct->length) / 1000;
                friction = loss.pressure_loss_pa / length;
            } else if (const auto *reducer =
                           dynamic_cast<const ductsystem::RectangularReducer *>(&c)) {
                width = detail::dimension(reducer->outlet_width);
                height = detail::dimension(reducer->outlet_height);
            }
            auto element = detail::name(c);
            if (loss.flow_path == pressureloss::FlowPath::Branch)
                element += " (branch)";
            if (loss.flow_path == pressureloss::FlowPath::Straight)
                element += " (straight)";
            out.rows.push_back({section, c.id, loss.flow_path, element,
                                loss.flow_cfm * 0.4719474432, width, height,
                                loss.reference_velocity_m_s,
                                loss.air_density_kg_m3 * loss.velocity_energy_m2_s2, length,
                                loss.loss_coefficient, friction, loss.pressure_loss_pa});
        }
        result.routes.push_back(std::move(out));
    }
    return result;
}
} // namespace dsd::application::reports
