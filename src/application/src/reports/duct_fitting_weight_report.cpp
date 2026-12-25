#include "ductsystem/models/rectangular/rectangular_damper.hpp"
#include "ductsystem/visitors/area_calculator.hpp"
#include "report_helpers.hpp"
namespace dsd::application::reports {
DuctFittingWeightReportData DuctFittingWeightReportGenerator::generate(const NetworkModel &model,
                                                                       ReportHeader header) const {
    if (!model.system)
        throw std::invalid_argument("Report model is missing");
    DuctFittingWeightReportData result{std::move(header), {}};
    ductsystem::AreaCalculatorVisitor area{model.system->config().fittings};
    for (const auto *node : model.system->preorder_traversal()) {
        const auto &c = node->component();
        if (dynamic_cast<const ductsystem::RectangularDamper *>(&c))
            continue;
        if (dynamic_cast<const ductsystem::RectangularDuct *>(&c))
            continue;
        const auto &rectangle = dynamic_cast<const ductsystem::RectangularSheetMetalComponent &>(c);
        double largest =
            std::max(detail::dimension(rectangle.width), detail::dimension(rectangle.height));
        if (const auto *reducer = dynamic_cast<const ductsystem::RectangularReducer *>(&c))
            largest = std::max({detail::dimension(reducer->inlet_width),
                                detail::dimension(reducer->inlet_height),
                                detail::dimension(reducer->outlet_width),
                                detail::dimension(reducer->outlet_height)});
        c.accept(static_cast<ductsystem::SheetMetalComponentConstVisitor &>(area));
        result.rows.push_back({c.id, detail::name(c), largest, area.area_m2()});
    }
    return result;
}
} // namespace dsd::application::reports
