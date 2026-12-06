#include "report_helpers.hpp"
namespace dsd::application::reports {
DuctWeightReportData DuctWeightReportGenerator::generate(const NetworkModel &model,
                                                         ReportHeader header) const {
    if (!model.system)
        throw std::invalid_argument("Report model is missing");
    DuctWeightReportData result{std::move(header), {}};
    for (const auto *node : model.system->preorder_traversal())
        if (const auto *duct =
                dynamic_cast<const ductsystem::RectangularDuct *>(&node->component()))
            result.rows.push_back({duct->id, detail::dimension(duct->width),
                                   detail::dimension(duct->height),
                                   detail::dimension(duct->length) / 1000});
    return result;
}
} // namespace dsd::application::reports
