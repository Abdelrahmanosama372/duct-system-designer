#include "workbook.hpp"
#include <regex>
namespace dsd::reports::excel {
namespace {
std::string narrow_formula(const std::string &formula, unsigned last_data, unsigned total) {
    // Template data span is C:CX (100 columns), CY is the total, CZ is its unit.
    const std::regex address(R"((\$?)([A-Z]{1,3})(\$?[0-9]+))");
    std::string out;
    std::size_t previous = 0;
    for (std::sregex_iterator it(formula.begin(), formula.end(), address), end; it != end; ++it) {
        const auto &match = *it;
        out += formula.substr(previous, static_cast<std::size_t>(match.position()) - previous);
        const auto col = column_index(match[2].str());
        const auto moved = col == 102 ? last_data : col >= 103 ? col - 103 + total : col;
        out += match[1].str() + column(moved) + match[3].str();
        previous = static_cast<std::size_t>(match.position() + match.length());
    }
    return out + formula.substr(previous);
}
} // namespace
void write_pressure_1(Workbook &workbook, const application::reports::PressureLossReport1Data &data,
                      const std::string &prefix) {
    if (data.sections.empty() || data.sections.size() > 100)
        throw std::invalid_argument("Invalid format 1 route size");
    const auto name = workbook.clone("Pressure Loss Report 1", prefix + " Pressure 1");
    auto &sheet = workbook.sheet(name);
    const unsigned count = static_cast<unsigned>(data.sections.size()), last = 2 + count,
                   total = 3 + count;
    for (auto row : sheet.root().child("sheetData").children("row")) {
        const auto row_number = row.attribute("r").as_uint();
        if (row_number < 14 || row_number > 41)
            continue;
        for (auto cell = row.child("c"); cell;) {
            const auto next = cell.next_sibling("c");
            const std::string ref = cell.attribute("r").value();
            const auto col = column_index(ref);
            if (col >= 3 && col <= 102 && col > last)
                row.remove_child(cell);
            else {
                const auto newcol = col >= 103 ? col - 103 + total : col;
                cell.attribute("r") =
                    (column(newcol) + ref.substr(ref.find_first_of("0123456789"))).c_str();
                if (auto f = cell.child("f")) {
                    if (f.text().get()[0])
                        f.text() = narrow_formula(f.text().get(), last, total).c_str();
                    if (f.attribute("ref")) {
                        std::string ref = f.attribute("ref").value();
                        const auto colon = ref.find(':');
                        if (colon != std::string::npos) {
                            auto end = ref.substr(colon + 1);
                            const auto endcol = column_index(end);
                            if (endcol >= 3 && endcol <= 102)
                                end = column(std::min(endcol, last)) +
                                      end.substr(end.find_first_of("0123456789"));
                            ref = ref.substr(0, colon + 1) + end;
                        }
                        f.attribute("ref") = ref.c_str();
                    }
                    // Cached outputs are stale after input changes. Excel recalculates on
                    // open.
                    cell.remove_child("v");
                }
            }
            cell = next;
        }
    }
    auto cols = sheet.root().child("cols");
    const auto visible_last = std::max(18u, total + 1);
    for (auto col = cols.first_child(); col;) {
        auto next = col.next_sibling();
        if (col.attribute("min").as_uint() > visible_last)
            cols.remove_child(col);
        else if (col.attribute("max").as_uint() > visible_last)
            col.attribute("max") = visible_last;
        col = next;
    }
    for (unsigned i = 0; i < count; ++i) {
        const unsigned col = 3 + i;
        const auto &section = data.sections[i];
        sheet.number(14, col, i + 1);
        sheet.number(27, col, i + 1);
        sheet.number(15, col, section.flow_cfm);
        sheet.number(17, col, section.length_m);
        sheet.number(20, col, section.width_mm);
        sheet.number(21, col, section.height_mm);
        for (unsigned r = 0; r < 10; ++r)
            sheet.number(28 + r, col, section.fittings[r]);
    }
    // The supplied total-flow formula only covers its original first 14 columns.
    sheet.formula(46, 17, "MAX(C16:" + column(last) + "16)");
    // Q44:Q48 belongs to the summary block, not the duct-column grid. Restore it
    // after narrowing.
    sheet.formula(44, 17, "Q45/249");
    sheet.formula(45, 17, "Q47+Q48");
    sheet.formula(47, 17, column(total) + "41");
    sheet.formula(48, 17, "G59");
    sheet.text(2, 3, utf8(data.header.project.project_name));
    sheet.text(2, 10, utf8(data.header.project.project_address));
    sheet.text(3, 3, utf8(data.header.network_name));
    sheet.text(3, 10, utf8(data.header.project.building_name));
    sheet.text(2, 16, "Date : " + data.header.date);
    sheet.text(3, 16, "Revision : " + utf8(data.header.project.revision));
    // No equipment losses are imported; exactly one endpoint grille is counted.
    for (unsigned row = 46; row <= 58; ++row)
        sheet.number(row, 6, 0);
    sheet.number(48, 6, data.supply_grilles);
    sheet.number(49, 6, data.return_grilles);
    if (auto dim = sheet.root().child("dimension"))
        dim.attribute("ref") = ("A1:" + column(std::max(18u, total + 1)) + "60").c_str();
    workbook.print_area(name, "$A$1:$" + column(std::max(18u, total + 1)) + "$60");
}
} // namespace dsd::reports::excel
