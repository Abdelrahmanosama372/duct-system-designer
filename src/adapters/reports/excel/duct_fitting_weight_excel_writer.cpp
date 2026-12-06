#include "workbook.hpp"
namespace dsd::reports::excel {
void write_fitting_weight(Workbook &workbook,
                          const application::reports::DuctFittingWeightReportData &data,
                          const std::string &prefix) {
    std::vector<unsigned> slots;
    for (unsigned row = 21; row < 135; ++row)
        if (row != 51 && row != 93)
            slots.push_back(row);
    const auto pages =
        std::max(std::size_t{1}, (data.rows.size() + slots.size() - 1) / slots.size());
    for (std::size_t page = 0; page < pages; ++page) {
        const auto name =
            workbook.clone("Ducts-Fittings", prefix + " Fittings " + std::to_string(page + 1));
        auto &sheet = workbook.sheet(name);
        weight_header(sheet, data.header, static_cast<unsigned>(page + 1));
        for (auto row : slots)
            for (unsigned col : {2u, 3u, 4u})
                sheet.clear(row, col);
        for (std::size_t i = 0; i < slots.size() && page * slots.size() + i < data.rows.size();
             ++i) {
            const auto &fitting = data.rows[page * slots.size() + i];
            const auto row = slots[i];
            sheet.text(row, 2, fitting.fitting_name);
            sheet.number(row, 3, fitting.largest_side_mm);
            sheet.number(row, 4, fitting.area_m2);
        }
        workbook.print_area(name, "$A$1:$L$135");
    }
}
} // namespace dsd::reports::excel
