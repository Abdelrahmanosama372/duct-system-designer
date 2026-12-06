#pragma once
// This private header is the only place where workbook/XML library types escape
// a .cpp.
#include "application/reports/report_data.hpp"
#include <OpenXLSX.hpp>
#include <filesystem>
#include <map>
#include <memory>
#include <pugixml.hpp>
#include <set>
namespace dsd::reports::excel {
std::string utf8(const std::wstring &text);
std::string column(unsigned value);
unsigned column_index(const std::string &address);
class Sheet {
  public:
    explicit Sheet(std::string xml);
    pugi::xml_node root() { return document_.document_element(); }
    pugi::xml_node cell(unsigned row, unsigned col);
    void text(unsigned row, unsigned col, const std::string &value);
    void number(unsigned row, unsigned col, double value);
    void formula(unsigned row, unsigned col, const std::string &value);
    void clear(unsigned row, unsigned col);
    std::string xml() const;

  private:
    pugi::xml_document document_;
};
class Workbook {
  public:
    explicit Workbook(const std::filesystem::path &source);
    Sheet &sheet(const std::string &name);
    std::string clone(const std::string &name, const std::string &desired);
    void hide(const std::string &name);
    void print_area(const std::string &name, const std::string &area);
    void save(const std::filesystem::path &output);

  private:
    OpenXLSX::XLZipArchive archive_;
    pugi::xml_document workbook_, relationships_, content_types_;
    std::map<std::string, std::pair<std::string, std::unique_ptr<Sheet>>> sheets_;
    std::set<std::string> dirty_;
    std::string unique_name(const std::string &name) const;
    void clone_relationships(const std::string &source, const std::string &destination,
                             const std::string &prefix);
};
void weight_header(Sheet &sheet, const application::reports::ReportHeader &header, unsigned page);
void write_duct_weight(Workbook &, const application::reports::DuctWeightReportData &,
                       const std::string &prefix);
void write_fitting_weight(Workbook &, const application::reports::DuctFittingWeightReportData &,
                          const std::string &prefix);
void write_pressure_1(Workbook &, const application::reports::PressureLossReport1Data &,
                      const std::string &prefix);
void write_pressure_2(Workbook &, const application::reports::PressureLossReport2Data &,
                      const std::string &prefix);
} // namespace dsd::reports::excel
