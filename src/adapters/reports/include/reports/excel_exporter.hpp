#pragma once
#include "application/reports/report_data.hpp"
#include <filesystem>
namespace dsd::reports {
class ExcelExporter {
  public:
    void export_workbook(const std::filesystem::path &template_file,
                         const std::filesystem::path &destination,
                         const std::vector<application::reports::ReportData> &reports) const;
};
} // namespace dsd::reports
