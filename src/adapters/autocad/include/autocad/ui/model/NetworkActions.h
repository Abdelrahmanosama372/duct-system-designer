#pragma once
#include "application/duct_annotations.hpp"
#include "application/network_3d_generator.hpp"
#include "autocad/ui/platform/Mfc.h"
#include "reports/report_manager.hpp"
#include <functional>
#include <string>
#include <vector>

inline constexpr UINT WM_DSD_NETWORK_UPDATED = WM_APP + 84;

namespace NetworkActions {
inline constexpr UINT ReportExportCompletedMessage = WM_APP + 98;

struct ReportExportCompletion {
    bool success;
    CString message;
};

using ReportExportHandler = bool (*)(const dsd::reports::ReportRequest &, HWND);
void SetReportExportHandler(ReportExportHandler handler);
bool RequestReportExport(const dsd::reports::ReportRequest &request, HWND window);

struct AnalysisLocateRequest {
    std::string network_id, item_id, document_key;
    bool terminal_sequence = false;
};

using AnalysisLocateHandler = bool (*)(const AnalysisLocateRequest &, HWND);
void SetAnalysisLocateHandler(AnalysisLocateHandler handler);
bool CanLocateAnalysisElement(const std::string &item_id);
bool RequestAnalysisLocate(const std::string &item_id, HWND window);
// Sequential editing uses the same Locate host, but advances only after Apply.
bool CanStartTerminalProperties();
bool StartTerminalProperties(HWND window);
bool AdvanceTerminalProperties();
void StopTerminalProperties();
CString TerminalPropertiesProgress();

struct BranchExclusionRequest {
    std::string network_id, segment_id;
};

using BranchExclusionHandler = bool (*)(const BranchExclusionRequest &, HWND);
void SetBranchExclusionHandler(BranchExclusionHandler handler);
bool RequestBranchExclusion(const BranchExclusionRequest &request, HWND window);
using DrawingChangeHandler = void (*)(const std::function<void()> &);
void SetDrawingChangeHandler(DrawingChangeHandler handler);
void CommitDrawingChange(const std::function<void()> &change);

struct MultiLevelRequest {
    enum class Kind {
        SetScope,
        AddRiser,
        RemoveRiser,
        AddConnection,
        ReplaceConnection,
        RemoveConnection,
        PickTerminal,
        PickDamper
    };
    Kind kind;
    std::string riser_id, connection_id, level_id;
    bool multi = true;
};

using MultiLevelHandler = bool (*)(const MultiLevelRequest &, HWND);
void SetMultiLevelHandler(MultiLevelHandler handler);
bool RequestMultiLevel(const MultiLevelRequest &request, HWND window);
enum class Action {
    MultiLevelEdit,
    PickRoot,
    PickAirTerminal,
    PickDamper,
    Refresh,
    RefreshLabels,
    FinishPropertyApply,
    GenerateGeometry,
    RemoveGeometry,
    GenerateAnnotations,
    RemoveAnnotations,
    SetVisualizationVisibility,
    DeleteNetwork,
    ClearAirTerminals,
    RemoveAirTerminalType,
    RegisterNetwork,
    Generate3DGeometry,
    ExcludeBranch,
    ExportReports
};

struct Geometry3DRequest {
    std::vector<std::string> network_ids;
    dsd::application::Model3DContent content;
};

inline constexpr UINT Export3DCompletedMessage = WM_APP + 96;

struct Geometry3DCompletion {
    bool success;
    CString message;
};

using Geometry3DHandler = bool (*)(const Geometry3DRequest &, HWND);
void SetGeometry3DHandler(Geometry3DHandler handler);
bool RequestGeometry3D(const Geometry3DRequest &request, HWND window);
enum class GeometryRepresentation { Outline, OutlineWithCenterlines };

struct GeometryRequest {
    std::string network_id;
    GeometryRepresentation representation = GeometryRepresentation::Outline;
    double reducer_length_mm = 300;
    double takeoff_length_mm = 150;
    double elbow_inside_radius_ratio = 1.0;
    std::wstring duct_layer = L"M-HVAC-DUCT", centerline_layer = L"M-HVAC-CENTERLINE";
    bool remove = false;
};

struct AnnotationRequest {
    std::string network_id;
    dsd::application::AnnotationSettings settings;
    bool remove = false;
};

struct VisibilityRequest {
    std::string network_id;
    bool visible = true;
};

using VisibilityHandler = bool (*)(const VisibilityRequest &, HWND);
using DeletionHandler = bool (*)(const std::string &, HWND);
void SetDeletionHandler(DeletionHandler handler);
bool RequestDeletion(const std::string &network_id, HWND notifyWindow);
void SetVisibilityHandler(VisibilityHandler handler);
bool RequestVisibility(const VisibilityRequest &request, HWND notifyWindow);
using LayerProvider = std::vector<std::wstring> (*)();
using AnnotationHandler = bool (*)(const AnnotationRequest &, HWND);
void SetAnnotationHandler(AnnotationHandler handler);
bool RequestAnnotations(const AnnotationRequest &request, HWND notifyWindow);
void SetTextStyleProvider(LayerProvider provider);
std::vector<std::wstring> DrawingTextStyles();
using GeometryHandler = bool (*)(const GeometryRequest &, HWND);
void SetLayerProvider(LayerProvider provider);
std::vector<std::wstring> DrawingLayers();
void SetGeometryHandler(GeometryHandler handler);
bool RequestGeometry(const GeometryRequest &request, HWND notifyWindow);
using Handler = bool (*)(Action, HWND);
void SetHandler(Handler handler);
bool Request(Action action, HWND notifyWindow);
bool RefreshLabels(HWND notifyWindow = nullptr);
bool FinishPropertyApply();
bool RequestRegistration(HWND notifyWindow);
using TerminalTypeRemovalHandler = bool (*)(const std::wstring &, HWND);
void SetTerminalTypeRemovalHandler(TerminalTypeRemovalHandler handler);
bool RequestTerminalTypeRemoval(const std::wstring &name, HWND notifyWindow);
} // namespace NetworkActions
