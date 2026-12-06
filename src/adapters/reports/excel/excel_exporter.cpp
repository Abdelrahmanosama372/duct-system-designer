#include "reports/excel_exporter.hpp"
#include "workbook.hpp"
#include <type_traits>
namespace dsd::reports {
void ExcelExporter::export_workbook(
    const std::filesystem::path &source, const std::filesystem::path &output,
    const std::vector<application::reports::ReportData> &reports) const {
    if (reports.empty())
        throw std::invalid_argument("No reports to export");
    if (std::filesystem::exists(output))
        throw std::invalid_argument("Report output already exists: " + output.string());
    if (output.extension() != ".xlsm")
        throw std::invalid_argument("The supplied macro-enabled template requires .xlsm output");
    excel::Workbook workbook{source};
    for (const auto &report : reports)
        std::visit(
            [&](const auto &data) {
                using T = std::decay_t<decltype(data)>;
                if constexpr (std::is_same_v<T, application::reports::DuctWeightReportData>)
                    excel::write_duct_weight(workbook, data, data.header.network_id);
                else if constexpr (std::is_same_v<
                                       T, application::reports::DuctFittingWeightReportData>)
                    excel::write_fitting_weight(workbook, data, data.header.network_id);
                else if constexpr (std::is_same_v<T, application::reports::PressureLossReport1Data>)
                    excel::write_pressure_1(workbook, data, data.header.network_id);
                else
                    excel::write_pressure_2(workbook, data, data.header.network_id);
            },
            report);
    for (const auto *name :
         {"Ducts", "Ducts-Fittings", "Pressure Loss Report 1", "Pressure Loss Report 2"})
        workbook.hide(name);
    workbook.save(output);
}
} // namespace dsd::reports
