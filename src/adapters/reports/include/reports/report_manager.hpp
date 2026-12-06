#pragma once
#include "application/application.hpp"
#include "application/reports/report_data.hpp"
#include <filesystem>
namespace dsd::reports {
struct ReportRequest {
    std::vector<std::string> network_ids;
    std::vector<application::reports::ReportType> reports;
    std::filesystem::path output_folder;
    bool separate_workbooks = false;
};
struct ReportExportResult {
    std::vector<std::filesystem::path> files;
    std::vector<std::string> notes;
};
class ReportManager {
  public:
    explicit ReportManager(std::filesystem::path data_directory);
    ReportExportResult export_reports(const application::DsdApplication &application,
                                      const ReportRequest &request) const;

  private:
    std::filesystem::path data_directory_;
};
} // namespace dsd::reports
