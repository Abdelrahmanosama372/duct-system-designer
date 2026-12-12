#include "reports/report_manager.hpp"
#include "reports/excel_exporter.hpp"
#include <chrono>
#include <iomanip>
#include <set>
#include <sstream>
namespace dsd::reports {
using namespace application::reports;
ReportManager::ReportManager(std::filesystem::path directory)
    : data_directory_(std::move(directory)) {}
ReportExportResult ReportManager::export_reports(const application::DsdApplication &application,
                                                 const ReportRequest &request) const {
    if (request.network_ids.empty() || request.reports.empty())
        throw std::invalid_argument("Select networks and report types before exporting");
    if (!std::filesystem::is_directory(request.output_folder))
        throw std::invalid_argument("Select an existing output folder");
    const auto today = std::chrono::year_month_day{
        std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())};
    std::ostringstream date;
    date << int(today.year()) << '-' << std::setw(2) << std::setfill('0') << unsigned(today.month())
         << '-' << std::setw(2) << unsigned(today.day());
    std::set<std::string> seen;
    std::set<ReportType> types;
    for (auto type : request.reports)
        if (!types.insert(type).second)
            throw std::invalid_argument("Duplicate requested report type");
    struct Output {
        std::filesystem::path file;
        std::vector<ReportData> data;
    };
    std::vector<Output> outputs;
    ReportExportResult result;
    std::unique_ptr<pressureloss::PressureLossTablesManager> tables;
    for (const auto &id : request.network_ids) {
        if (!seen.insert(id).second)
            throw std::invalid_argument("Duplicate requested network");
        const auto &record = application.registered_network_record(id);
        if (record.network.multi_level)
            throw std::invalid_argument("Multi-level reports are not available in this version");
        if (!record.consistent() || !record.model)
            throw std::invalid_argument(id + ": register a consistent network before reporting");
        ReportHeader header{
            application.project_information().value_or(application::ProjectInformation{}), id,
            record.network.name, record.network.system_type, date.str()};
        std::vector<ReportData> data;
        for (auto type : request.reports) {
            switch (type) {
            case ReportType::DuctWeight:
                data.push_back(DuctWeightReportGenerator{}.generate(*record.model, header));
                break;
            case ReportType::DuctFittingWeight:
                data.push_back(DuctFittingWeightReportGenerator{}.generate(*record.model, header));
                break;
            case ReportType::PressureLoss1:
                data.push_back(PressureLossReport1Generator{}.generate(*record.model, header));
                break;
            case ReportType::PressureLoss2:
                if (record.network.system_type != application::NetworkSystemType::Supply) {
                    result.notes.push_back(
                        id + ": Pressure Loss Report 2 omitted for a non-supply system");
                    break;
                }
                if (!tables)
                    tables = std::make_unique<pressureloss::PressureLossTablesManager>(
                        data_directory_ / "pressure_loss/config.yaml");
                data.push_back(PressureLossReport2Generator{}.generate(
                    *record.model, application.calculate_network_pressure_loss(id, *tables),
                    header));
                break;
            default:
                throw std::invalid_argument("Unsupported report type");
            }
        }
        if (data.empty())
            continue;
        if (request.separate_workbooks)
            outputs.push_back({request.output_folder / (id + "_Reports.xlsm"), std::move(data)});
        else {
            if (outputs.empty())
                outputs.push_back({request.output_folder / "DSD_System_Reports.xlsm", {}});
            auto &target = outputs.front().data;
            target.insert(target.end(), std::make_move_iterator(data.begin()),
                          std::make_move_iterator(data.end()));
        }
    }
    if (outputs.empty())
        throw std::invalid_argument("No selected reports apply to these networks");
    for (const auto &output : outputs)
        if (std::filesystem::exists(output.file))
            throw std::invalid_argument("Report already exists: " + output.file.string() +
                                        ". Choose another output folder.");
    // Stage every workbook first. Publication failures remove only files created
    // by this operation.
    std::vector<std::filesystem::path> staged;
    try {
        for (const auto &output : outputs) {
            auto temp = output.file;
            temp.replace_filename(output.file.stem().string() + ".dsd-stage.xlsm");
            if (std::filesystem::exists(temp))
                throw std::invalid_argument("Temporary report already exists: " + temp.string());
            staged.push_back(temp);
            ExcelExporter{}.export_workbook(data_directory_ / "reports/system_reports.xlsm", temp,
                                            output.data);
        }
        for (std::size_t i = 0; i < outputs.size(); ++i) {
            // Exclusive copy prevents a concurrent export from overwriting an
            // existing destination.
            std::filesystem::copy_file(staged[i], outputs[i].file,
                                       std::filesystem::copy_options::none);
            result.files.push_back(outputs[i].file);
        }
        for (const auto &temp : staged)
            std::filesystem::remove(temp);
    } catch (...) {
        std::error_code ignored;
        for (const auto &temp : staged)
            std::filesystem::remove(temp, ignored);
        for (const auto &file : result.files)
            std::filesystem::remove(file, ignored);
        throw;
    }
    return result;
}
} // namespace dsd::reports
