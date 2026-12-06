#include "workbook.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iomanip>
#include <sstream>
namespace dsd::reports::excel {
namespace {
void parse(pugi::xml_document &document, const std::string &xml) {
    const auto result =
        document.load_buffer(xml.data(), xml.size(), pugi::parse_default | pugi::parse_declaration);
    if (!result)
        throw std::invalid_argument(std::string("Invalid Excel template XML: ") +
                                    result.description());
}
std::string serialize(const pugi::xml_document &document) {
    std::ostringstream out;
    document.save(out, "", pugi::format_raw, pugi::encoding_utf8);
    return out.str();
}
void attribute(pugi::xml_node node, const char *name, const std::string &value) {
    auto attr = node.attribute(name);
    if (!attr)
        attr = node.append_attribute(name);
    attr.set_value(value.c_str());
}
void value(pugi::xml_node cell, const std::string &text, const char *type) {
    for (auto node = cell.first_child(); node;) {
        auto next = node.next_sibling();
        if (std::string(node.name()) != "extLst")
            cell.remove_child(node);
        node = next;
    }
    cell.remove_attribute("t");
    if (std::string(type) == "inlineStr") {
        cell.append_attribute("t") = type;
        auto t = cell.append_child("is").append_child("t");
        t.append_attribute("xml:space") = "preserve";
        t.text() = text.c_str();
    } else
        cell.append_child(type).text() = text.c_str();
}
} // namespace
std::string utf8(const std::wstring &text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        std::uint32_t cp = static_cast<std::uint32_t>(text[i]);
        if constexpr (sizeof(wchar_t) == 2)
            if (cp >= 0xd800 && cp <= 0xdbff) {
                if (++i == text.size())
                    throw std::invalid_argument("Invalid report text");
                const auto low = static_cast<std::uint32_t>(text[i]);
                if (low < 0xdc00 || low > 0xdfff)
                    throw std::invalid_argument("Invalid report text");
                cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
            }
        if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
            throw std::invalid_argument("Invalid report text");
        if (cp < 0x80)
            out += static_cast<char>(cp);
        else if (cp < 0x800) {
            out += static_cast<char>(0xc0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 63));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xe0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 63));
            out += static_cast<char>(0x80 | (cp & 63));
        } else {
            out += static_cast<char>(0xf0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 63));
            out += static_cast<char>(0x80 | ((cp >> 6) & 63));
            out += static_cast<char>(0x80 | (cp & 63));
        }
    }
    return out;
}
std::string column(unsigned col) {
    std::string out;
    while (col) {
        --col;
        out.insert(out.begin(), static_cast<char>('A' + col % 26));
        col /= 26;
    }
    return out;
}
unsigned column_index(const std::string &address) {
    unsigned result = 0;
    for (char c : address) {
        if (c < 'A' || c > 'Z')
            break;
        result = result * 26 + static_cast<unsigned>(c - 'A' + 1);
    }
    return result;
}
Sheet::Sheet(std::string xml) { parse(document_, xml); }
pugi::xml_node Sheet::cell(unsigned row, unsigned col) {
    auto data = root().child("sheetData");
    if (!data)
        data = root().append_child("sheetData");
    pugi::xml_node target;
    for (auto candidate : data.children("row")) {
        const auto index = candidate.attribute("r").as_uint();
        if (index == row) {
            target = candidate;
            break;
        }
        if (index > row) {
            target = data.insert_child_before("row", candidate);
            break;
        }
    }
    if (!target)
        target = data.append_child("row");
    attribute(target, "r", std::to_string(row));
    const auto reference = column(col) + std::to_string(row);
    for (auto candidate : target.children("c")) {
        if (reference == candidate.attribute("r").value())
            return candidate;
        if (column_index(candidate.attribute("r").value()) > col) {
            auto c = target.insert_child_before("c", candidate);
            c.append_attribute("r") = reference.c_str();
            return c;
        }
    }
    auto c = target.append_child("c");
    c.append_attribute("r") = reference.c_str();
    return c;
}
void Sheet::text(unsigned row, unsigned col, const std::string &text) {
    value(cell(row, col), text, "inlineStr");
}
void Sheet::number(unsigned row, unsigned col, double number) {
    if (!std::isfinite(number))
        throw std::invalid_argument("Report value must be finite");
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(17) << number;
    value(cell(row, col), stream.str(), "v");
}
void Sheet::formula(unsigned row, unsigned col, const std::string &formula) {
    value(cell(row, col), formula, "f");
}
void Sheet::clear(unsigned row, unsigned col) {
    auto c = cell(row, col);
    while (c.first_child())
        c.remove_child(c.first_child());
    c.remove_attribute("t");
}
std::string Sheet::xml() const { return serialize(document_); }
Workbook::Workbook(const std::filesystem::path &source) {
    const auto source_utf8 = source.u8string();
    archive_.open(std::string(source_utf8.begin(), source_utf8.end()));
    parse(workbook_, archive_.getEntry("xl/workbook.xml"));
    parse(relationships_, archive_.getEntry("xl/_rels/workbook.xml.rels"));
    parse(content_types_, archive_.getEntry("[Content_Types].xml"));
    for (auto node : workbook_.document_element().child("sheets").children("sheet")) {
        const std::string id = node.attribute("r:id").value();
        if (id.empty())
            continue;
        for (auto rel : relationships_.document_element().children("Relationship"))
            if (id == rel.attribute("Id").value()) {
                std::string target = rel.attribute("Target").value();
                if (target.starts_with('/'))
                    target.erase(0, 1);
                else
                    target = "xl/" + target;
                if (archive_.hasEntry(target))
                    sheets_.emplace(
                        node.attribute("name").value(),
                        std::make_pair(target, std::make_unique<Sheet>(archive_.getEntry(target))));
            }
    }
    auto calc = workbook_.document_element().child("calcPr");
    if (!calc)
        calc = workbook_.document_element().append_child("calcPr");
    attribute(calc, "calcMode", "auto");
    attribute(calc, "fullCalcOnLoad", "1");
    attribute(calc, "forceFullCalc", "1");
}
Sheet &Workbook::sheet(const std::string &name) {
    dirty_.insert(name);
    return *sheets_.at(name).second;
}
std::string Workbook::unique_name(const std::string &requested) const {
    auto base = requested;
    for (auto &c : base)
        if (std::string("[]:*?/\\").find(c) != std::string::npos)
            c = '_';
    if (base.empty())
        base = "Report";
    // Sheet names are intentionally ASCII network IDs and report suffixes.
    base = base.substr(0, 31);
    auto name = base;
    unsigned count = 1;
    while (sheets_.contains(name)) {
        auto suffix = "_" + std::to_string(count++);
        name = base.substr(0, 31 - suffix.size()) + suffix;
    }
    return name;
}
std::string Workbook::clone(const std::string &source, const std::string &requested) {
    const auto name = unique_name(requested);
    auto sheets = workbook_.document_element().child("sheets");
    unsigned sheet_id = 0;
    for (auto node : sheets.children("sheet"))
        sheet_id = std::max(sheet_id, node.attribute("sheetId").as_uint());
    ++sheet_id;
    std::string path = "xl/worksheets/dsd" + std::to_string(sheet_id) + ".xml";
    const auto id = "dsdReport" + std::to_string(sheet_id);
    auto node = sheets.append_child("sheet");
    node.append_attribute("name") = name.c_str();
    node.append_attribute("sheetId") = sheet_id;
    node.append_attribute("r:id") = id.c_str();
    auto rel = relationships_.document_element().append_child("Relationship");
    rel.append_attribute("Id") = id.c_str();
    rel.append_attribute("Type") = "http://schemas.openxmlformats.org/"
                                   "officeDocument/2006/relationships/worksheet";
    rel.append_attribute("Target") = ("worksheets/dsd" + std::to_string(sheet_id) + ".xml").c_str();
    auto type = content_types_.document_element().append_child("Override");
    type.append_attribute("PartName") = ("/" + path).c_str();
    type.append_attribute("ContentType") =
        "application/"
        "vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml";
    const auto &original = sheets_.at(source);
    clone_relationships(original.first, path, "dsd" + std::to_string(sheet_id) + "_");
    sheets_.emplace(name, std::make_pair(path, std::make_unique<Sheet>(original.second->xml())));
    auto names = workbook_.document_element().child("definedNames");
    const auto source_index = [&] {
        unsigned index = 0;
        for (auto item : sheets.children("sheet")) {
            if (source == item.attribute("name").value())
                return index;
            ++index;
        }
        throw std::invalid_argument("Template sheet not found");
    }();
    unsigned destination = 0;
    for (auto item : sheets.children("sheet")) {
        (void)item;
        ++destination;
    }
    --destination;
    std::vector<pugi::xml_node> copies;
    for (auto item : names.children("definedName"))
        if (item.attribute("localSheetId") &&
            item.attribute("localSheetId").as_uint() == source_index)
            copies.push_back(item);
    for (auto item : copies) {
        auto copy = names.append_copy(item);
        copy.attribute("localSheetId") = destination;
        std::string text = item.text().get();
        const auto exclamation = text.find('!');
        if (exclamation != std::string::npos)
            copy.text() = ("'" + name + "'" + text.substr(exclamation)).c_str();
    }
    // Clones must not duplicate the VBA code name owned by the original sheet.
    auto &cloned = *sheets_.at(name).second;
    cloned.root().child("sheetPr").remove_attribute("codeName");
    for (auto view : cloned.root().child("sheetViews").children("sheetView"))
        view.remove_attribute("tabSelected");
    dirty_.insert(name);
    return name;
}
void Workbook::clone_relationships(const std::string &source, const std::string &destination,
                                   const std::string &prefix) {
    // Drawings, VML controls and their properties belong to one worksheet.
    // Give each output sheet its own copies while sharing immutable images and
    // printer binaries. Original template parts remain untouched.
    std::map<std::string, std::string> copied{{source, destination}};
    std::function<void(const std::string &, const std::string &)> clone = [&](const auto &from,
                                                                              const auto &to) {
        const std::filesystem::path from_path{from}, to_path{to};
        const auto rel_path =
            (from_path.parent_path() / "_rels" / (from_path.filename().string() + ".rels"))
                .generic_string();
        if (!archive_.hasEntry(rel_path))
            return;
        pugi::xml_document rels;
        parse(rels, archive_.getEntry(rel_path));
        for (auto rel : rels.document_element().children("Relationship")) {
            if (std::string(rel.attribute("TargetMode").value()) == "External")
                continue;
            std::filesystem::path target{rel.attribute("Target").value()};
            const auto original =
                (target.is_absolute() ? target.relative_path() : from_path.parent_path() / target)
                    .lexically_normal();
            auto replacement = original;
            if (original.extension() == ".xml" || original.extension() == ".vml") {
                const auto key = original.generic_string();
                if (const auto found = copied.find(key); found != copied.end())
                    replacement = found->second;
                else {
                    replacement = original.parent_path() / (prefix + original.filename().string());
                    copied.emplace(key, replacement.generic_string());
                    archive_.addEntry(replacement.generic_string(), archive_.getEntry(key));
                    auto types = content_types_.document_element();
                    for (auto type : types.children("Override"))
                        if ("/" + key == type.attribute("PartName").value()) {
                            auto copy = types.append_copy(type);
                            copy.attribute("PartName") =
                                ("/" + replacement.generic_string()).c_str();
                            break;
                        }
                    clone(key, replacement.generic_string());
                }
            }
            rel.attribute("Target") =
                replacement.lexically_relative(to_path.parent_path()).generic_string().c_str();
        }
        archive_.addEntry(
            (to_path.parent_path() / "_rels" / (to_path.filename().string() + ".rels"))
                .generic_string(),
            serialize(rels));
    };
    clone(source, destination);
}
void Workbook::hide(const std::string &name) {
    for (auto sheet : workbook_.document_element().child("sheets").children("sheet"))
        if (name == sheet.attribute("name").value())
            attribute(sheet, "state", "hidden");
}
void Workbook::print_area(const std::string &name, const std::string &area) {
    auto root = workbook_.document_element();
    auto names = root.child("definedNames");
    if (!names)
        names = root.append_child("definedNames");
    unsigned index = 0;
    for (auto sheet : root.child("sheets").children("sheet")) {
        if (name == sheet.attribute("name").value())
            break;
        ++index;
    }
    for (auto n : names.children("definedName"))
        if (std::string(n.attribute("name").value()) == "_xlnm.Print_Area" &&
            n.attribute("localSheetId").as_uint() == index) {
            n.text() = ("'" + name + "'!" + area).c_str();
            return;
        }
    auto n = names.append_child("definedName");
    n.append_attribute("name") = "_xlnm.Print_Area";
    n.append_attribute("localSheetId") = index;
    n.text() = ("'" + name + "'!" + area).c_str();
}
void Workbook::save(const std::filesystem::path &output) {
    // Excel must open on a visible output sheet rather than a hidden template.
    unsigned index = 0;
    for (auto node : workbook_.document_element().child("sheets").children("sheet")) {
        if (std::string(node.attribute("state").value()).empty() ||
            std::string(node.attribute("state").value()) == "visible") {
            for (auto view :
                 workbook_.document_element().child("bookViews").children("workbookView")) {
                attribute(view, "activeTab", std::to_string(index));
                attribute(view, "firstSheet", std::to_string(index));
            }
            break;
        }
        ++index;
    }
    // Only touched XML entries are replaced; opaque VBA, drawings and other
    // support parts survive verbatim.
    for (const auto &name : dirty_) {
        const auto &entry = sheets_.at(name);
        // Formula results belong to the old template inputs. Excel recalculates
        // the retained formulas on opening; never expose sample cached results.
        for (auto row : entry.second->root().child("sheetData").children("row"))
            for (auto cell : row.children("c"))
                if (cell.child("f"))
                    cell.remove_child("v");
        archive_.addEntry(entry.first, entry.second->xml());
    }
    archive_.addEntry("xl/workbook.xml", serialize(workbook_));
    archive_.addEntry("xl/_rels/workbook.xml.rels", serialize(relationships_));
    archive_.addEntry("[Content_Types].xml", serialize(content_types_));
    const auto output_utf8 = output.u8string();
    archive_.save(std::string(output_utf8.begin(), output_utf8.end()));
}
void weight_header(Sheet &sheet, const application::reports::ReportHeader &header, unsigned page) {
    sheet.text(2, 9, utf8(header.project.project_number));
    sheet.text(2, 11, header.date);
    sheet.number(4, 9, page);
    sheet.number(4, 10, page);
    sheet.text(4, 11, utf8(header.project.author));
    sheet.text(5, 2, utf8(header.network_name));
    sheet.clear(6,
                9); // Remove sample checker; there is no corresponding project field yet.
}
} // namespace dsd::reports::excel
