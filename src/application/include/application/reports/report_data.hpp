#pragma once
#include "application/network_model.hpp"
#include "application/network_pressure_loss.hpp"
#include "application/project_information.hpp"
#include <array>
#include <variant>
namespace dsd::application::reports {
enum class ReportType { DuctWeight, DuctFittingWeight, PressureLoss1, PressureLoss2 };
struct ReportHeader {
    ProjectInformation project;
    std::string network_id;
    std::wstring network_name;
    NetworkSystemType system_type;
    std::string date;
};
struct DuctWeightRow {
    int component_id;
    double width_mm, height_mm, length_m;
};
struct DuctWeightReportData {
    ReportHeader header;
    std::vector<DuctWeightRow> rows;
};
struct DuctFittingWeightRow {
    int component_id;
    std::string fitting_name;
    double largest_side_mm, area_m2;
};
struct DuctFittingWeightReportData {
    ReportHeader header;
    std::vector<DuctFittingWeightRow> rows;
};
// Matches the supplied format's fitting rows 28..37. Takeoffs are deliberately
// omitted.
enum class FittingCount {
    Elbow30,
    Elbow45,
    Elbow90,
    Tee45,
    Tee90,
    EndTee,
    BranchTee,
    Transition,
    Contraction,
    WireMesh,
    Count
};
struct PressureLoss1Section {
    int component_id;
    double flow_cfm, length_m, width_mm, height_mm;
    std::array<int, static_cast<std::size_t>(FittingCount::Count)> fittings{};
};
struct PressureLossReport1Data {
    ReportHeader header;
    std::string terminal_id;
    double route_length_m = 0;
    std::vector<PressureLoss1Section> sections;
    int supply_grilles = 0, return_grilles = 0;
};
struct PressureLoss2Row {
    std::string section_id;
    int component_id;
    pressureloss::FlowPath flow_path;
    std::string element;
    double flow_l_s, width_mm, height_mm, velocity_m_s, velocity_pressure_pa, length_m, coefficient,
        friction_pa_m, loss_pa;
};
struct PressureLoss2Route {
    std::string terminal_id;
    bool maximum_loss = false;
    double total_loss_pa = 0;
    std::vector<PressureLoss2Row> rows;
};
struct PressureLossReport2Data {
    ReportHeader header;
    std::vector<PressureLoss2Route> routes;
};
using ReportData = std::variant<DuctWeightReportData, DuctFittingWeightReportData,
                                PressureLossReport1Data, PressureLossReport2Data>;
class DuctWeightReportGenerator {
  public:
    DuctWeightReportData generate(const NetworkModel &, ReportHeader) const;
};
class DuctFittingWeightReportGenerator {
  public:
    DuctFittingWeightReportData generate(const NetworkModel &, ReportHeader) const;
};
class PressureLossReport1Generator {
  public:
    PressureLossReport1Data generate(const NetworkModel &, ReportHeader) const;
};
class PressureLossReport2Generator {
  public:
    PressureLossReport2Data generate(const NetworkModel &, const NetworkPressureLossResult &,
                                     ReportHeader) const;
};
} // namespace dsd::application::reports
