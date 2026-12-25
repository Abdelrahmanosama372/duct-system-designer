#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "report_helpers.hpp"
#include <numbers>
namespace dsd::application::reports {
PressureLossReport1Data PressureLossReport1Generator::generate(const NetworkModel &model,
                                                               ReportHeader header) const {
    if (!model.system)
        throw std::invalid_argument("Report model is missing");
    const auto ends = detail::endpoints(model);
    std::vector<const ductsystem::SheetMetalNode *> current, best;
    std::string terminal;
    double best_length = -1;
    std::function<void(const ductsystem::SheetMetalNode &, double)> walk = [&](const auto &node,
                                                                               double length) {
        current.push_back(&node);
        if (const auto *duct = dynamic_cast<const ductsystem::RectangularDuct *>(&node.component()))
            length += detail::dimension(duct->length);
        if (const auto found = ends.find(node.component().id);
            found != ends.end() && length > best_length) {
            best = current;
            terminal = found->second;
            best_length = length;
        }
        for (const auto &child : node.children())
            walk(*child, length);
        current.pop_back();
    };
    walk(model.system->dftree().root(), 0);
    if (best.empty())
        throw std::invalid_argument("Report requires a terminal route");
    PressureLossReport1Data result{std::move(header), terminal, best_length / 1000, {}, 0, 0};
    for (const auto *node : best) {
        const auto &c = node->component();
        if (dynamic_cast<const ductsystem::RectangularDamper *>(&c))
            continue;
        if (const auto *duct = dynamic_cast<const ductsystem::RectangularDuct *>(&c)) {
            result.sections.push_back({duct->id,
                                       duct->flow,
                                       detail::dimension(duct->length) / 1000,
                                       detail::dimension(duct->width),
                                       detail::dimension(duct->height),
                                       {}});
            continue;
        }
        if (result.sections.empty())
            throw std::invalid_argument("Fitting has no upstream report duct");
        std::optional<FittingCount> category;
        if (const auto *elbow = dynamic_cast<const ductsystem::RectangularElbow *>(&c)) {
            const double degrees = std::abs(elbow->angle) * 180 / std::numbers::pi;
            category = degrees <= 30 + 1e-8   ? FittingCount::Elbow30
                       : degrees <= 45 + 1e-8 ? FittingCount::Elbow45
                                              : FittingCount::Elbow90;
        } else if (const auto *reducer = dynamic_cast<const ductsystem::RectangularReducer *>(&c)) {
            const double inlet =
                detail::dimension(reducer->inlet_width) * detail::dimension(reducer->inlet_height);
            const double outlet = detail::dimension(reducer->outlet_width) *
                                  detail::dimension(reducer->outlet_height);
            category = outlet < inlet ? FittingCount::Contraction : FittingCount::Transition;
        }
        if (category)
            ++result.sections.back().fittings[static_cast<std::size_t>(*category)];
    }
    if (result.sections.size() > 100)
        throw std::invalid_argument("Pressure Loss Report 1 supports up to 100 ducts per route");
    const bool endpoint_is_terminal=std::any_of(model.topology.air_terminals.begin(),model.topology.air_terminals.end(),[&](const auto& item){return item.block.id==terminal;});
    if (endpoint_is_terminal && result.header.system_type == NetworkSystemType::Supply)
        result.supply_grilles = 1;
    else if(endpoint_is_terminal)
        result.return_grilles = 1;
    return result;
}
} // namespace dsd::application::reports
