#include "workbook.hpp"
#include <sstream>
namespace dsd::reports::excel {
void write_pressure_2(Workbook &workbook, const application::reports::PressureLossReport2Data &data,
                      const std::string &prefix) {
    const auto name = workbook.clone("Pressure Loss Report 2", prefix + " Pressure 2");
    auto &sheet = workbook.sheet(name);
    sheet.text(3, 2, utf8(data.header.project.project_name));
    sheet.text(4, 2, data.header.date);
    sheet.clear(5, 2);
    sheet.text(6, 2, utf8(data.header.project.client_name));
    sheet.text(7, 2, utf8(data.header.project.project_address));
    sheet.text(8, 2, utf8(data.header.project.project_number));
    sheet.text(9, 2, utf8(data.header.project.organization_name));
    sheet.clear(10, 2);
    sheet.text(11, 2, utf8(data.header.project.building_name));
    sheet.text(12, 2, utf8(data.header.project.author));
    sheet.text(14, 1, utf8(data.header.network_name));
    sheet.text(16, 2, "Supply Air");
    sheet.text(17, 2, "Supply Air");
    sheet.text(18, 2, utf8(data.header.network_name));
    sheet.text(19, 2, data.header.network_id);
    auto rows = sheet.root().child("sheetData");
    pugi::xml_document prototypes;
    auto heading = prototypes.append_copy(sheet.cell(21, 1).parent());
    auto labels = prototypes.append_copy(sheet.cell(22, 1).parent());
    auto sample = prototypes.append_copy(sheet.cell(25, 1).parent());
    for (auto row = rows.first_child(); row;) {
        auto next = row.next_sibling();
        if (row.attribute("r").as_uint() >= 21)
            rows.remove_child(row);
        row = next;
    }
    auto merges = sheet.root().child("mergeCells");
    for (auto merge = merges.first_child(); merge;) {
        auto next = merge.next_sibling();
        std::string ref = merge.attribute("ref").value();
        const auto first =
            static_cast<unsigned>(std::stoul(ref.substr(ref.find_first_of("0123456789"))));
        if (first >= 21)
            merges.remove_child(merge);
        merge = next;
    }
    auto append_row = [&](pugi::xml_node prototype, unsigned row_number) {
        auto row = rows.append_copy(prototype);
        row.attribute("r") = row_number;
        for (auto c : row.children("c")) {
            c.attribute("r") =
                (column(column_index(c.attribute("r").value())) + std::to_string(row_number))
                    .c_str();
            while (c.first_child())
                c.remove_child(c.first_child());
            c.remove_attribute("t");
        }
    };
    unsigned row = 21;
    for (const auto &route : data.routes) {
        append_row(heading, row);
        sheet.text(row, 1,
                   (route.maximum_loss ? "Maximum pressure-loss route — " : (route.terminal_id.starts_with("DUCT-")?"Duct endpoint route — ":"Terminal route — ")) +
                       route.terminal_id);
        auto merge = merges.append_child("mergeCell");
        merge.append_attribute("ref") =
            ("A" + std::to_string(row) + ":K" + std::to_string(row)).c_str();
        ++row;
        append_row(labels, row);
        const char *captions[] = {"Section",          "Element",
                                  "Flow (L/s)",       "Size (mm)",
                                  "Velocity (m/s)",   "Velocity Pressure (Pa)",
                                  "Length (m)",       "Loss Coefficient",
                                  "Friction (Pa/m)",  "Pressure Loss (Pa)",
                                  "Section Loss (Pa)"};
        for (unsigned col = 1; col <= 11; ++col)
            sheet.text(row, col, captions[col - 1]);
        ++row;
        for (std::size_t i = 0; i < route.rows.size();) {
            const auto first = i;
            double total = 0;
            while (i < route.rows.size() &&
                   route.rows[i].section_id == route.rows[first].section_id)
                total += route.rows[i++].loss_pa;
            for (auto j = first; j < i; ++j) {
                const auto &value = route.rows[j];
                append_row(sample, row);
                if (j == first)
                    sheet.text(row, 1, value.section_id);
                sheet.text(row, 2, value.element + " #" + std::to_string(value.component_id));
                sheet.number(row, 3, value.flow_l_s);
                std::ostringstream dimensions;
                dimensions << value.width_mm << " x " << value.height_mm;
                sheet.text(row, 4, dimensions.str());
                sheet.number(row, 5, value.velocity_m_s);
                sheet.number(row, 6, value.velocity_pressure_pa);
                if (value.length_m > 0)
                    sheet.number(row, 7, value.length_m);
                sheet.number(row, 8, value.coefficient);
                if (value.length_m > 0)
                    sheet.number(row, 9, value.friction_pa_m);
                sheet.number(row, 10, value.loss_pa);
                if (j == first)
                    sheet.number(row, 11, total);
                ++row;
            }
        }
        append_row(labels, row);
        sheet.text(row, 2, "Route total");
        sheet.number(row, 10, route.total_loss_pa);
        row += 2;
    }
    unsigned count = 0;
    for (auto merge : merges.children("mergeCell")) {
        (void)merge;
        ++count;
    }
    if (merges.attribute("count"))
        merges.attribute("count") = count;
    else
        merges.append_attribute("count") = count;
    if (auto dimension = sheet.root().child("dimension"))
        dimension.attribute("ref") = ("A1:K" + std::to_string(row)).c_str();
    workbook.print_area(name, "$A$1:$K$" + std::to_string(row));
}
} // namespace dsd::reports::excel
