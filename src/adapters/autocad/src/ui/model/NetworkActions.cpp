#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"

namespace {
NetworkActions::Handler handler = nullptr;
NetworkActions::MultiLevelHandler multiLevelHandler = nullptr;
NetworkActions::BranchExclusionHandler branchExclusionHandler = nullptr;
NetworkActions::ReportExportHandler reportExportHandler = nullptr;
NetworkActions::DrawingChangeHandler drawingChangeHandler = nullptr;
NetworkActions::GeometryHandler geometryHandler = nullptr;
NetworkActions::Geometry3DHandler geometry3DHandler = nullptr;
NetworkActions::LayerProvider layerProvider = nullptr, textStyleProvider = nullptr;
NetworkActions::AnnotationHandler annotationHandler = nullptr;
NetworkActions::VisibilityHandler visibilityHandler = nullptr;
NetworkActions::DeletionHandler deletionHandler = nullptr;
NetworkActions::TerminalTypeRemovalHandler terminalTypeRemovalHandler = nullptr;
} // namespace

void NetworkActions::SetHandler(Handler value) {
    handler = value;
}

void NetworkActions::SetLayerProvider(LayerProvider value) {
    layerProvider = value;
}

std::vector<std::wstring> NetworkActions::DrawingLayers() {
    return layerProvider ? layerProvider() : std::vector<std::wstring>{};
}

void NetworkActions::SetGeometryHandler(GeometryHandler value) {
    geometryHandler = value;
}

bool NetworkActions::RequestGeometry(const GeometryRequest &request, HWND window) {
    if (geometryHandler)
        return geometryHandler(request, window);
    NetworkSession::Current().message = L"Geometry drawing requires AutoCAD.";
    return false;
}

bool NetworkActions::RefreshLabels(HWND notifyWindow) {
    return handler && handler(Action::RefreshLabels, notifyWindow);
}

bool NetworkActions::FinishPropertyApply() {
    return handler && handler(Action::FinishPropertyApply, nullptr);
}

bool NetworkActions::Request(Action action, HWND notifyWindow) {
    if (handler)
        return handler(action, notifyWindow);
    NetworkSession::Current().message = L"Drawing selection requires AutoCAD.";
    return false;
}

void NetworkActions::SetTextStyleProvider(LayerProvider value) {
    textStyleProvider = value;
}

std::vector<std::wstring> NetworkActions::DrawingTextStyles() {
    return textStyleProvider ? textStyleProvider() : std::vector<std::wstring>{};
}

void NetworkActions::SetAnnotationHandler(AnnotationHandler value) {
    annotationHandler = value;
}

bool NetworkActions::RequestAnnotations(const AnnotationRequest &request, HWND window) {
    if (annotationHandler)
        return annotationHandler(request, window);
    NetworkSession::Current().message = L"Annotation drawing requires AutoCAD.";
    return false;
}

void NetworkActions::SetVisibilityHandler(VisibilityHandler value) {
    visibilityHandler = value;
}

bool NetworkActions::RequestVisibility(const VisibilityRequest &request, HWND window) {
    if (visibilityHandler)
        return visibilityHandler(request, window);
    NetworkSession::Current().message = L"Visualization visibility requires AutoCAD.";
    return false;
}

void NetworkActions::SetDrawingChangeHandler(DrawingChangeHandler value) {
    drawingChangeHandler = value;
}

void NetworkActions::CommitDrawingChange(const std::function<void()> &change) {
    if (drawingChangeHandler)
        drawingChangeHandler(change);
    else
        change();
}

void NetworkActions::SetDeletionHandler(DeletionHandler value) {
    deletionHandler = value;
}

bool NetworkActions::RequestDeletion(const std::string &id, HWND window) {
    if (deletionHandler)
        return deletionHandler(id, window);
    NetworkSession::Current().message = L"Network deletion requires AutoCAD.";
    return false;
}

void NetworkActions::SetTerminalTypeRemovalHandler(TerminalTypeRemovalHandler value) {
    terminalTypeRemovalHandler = value;
}

bool NetworkActions::RequestTerminalTypeRemoval(const std::wstring &name, HWND window) {
    if (terminalTypeRemovalHandler)
        return terminalTypeRemovalHandler(name, window);
    NetworkSession::Current().message = L"Changing terminal selection requires AutoCAD.";
    return false;
}

// Native AutoCAD registration uses the same command queue as drawing mutations.
// The standalone UI harness retains direct registration without an AutoCAD host.
bool NetworkActions::RequestRegistration(HWND window) {
    if (handler)
        return handler(Action::RegisterNetwork, window);
    NetworkSession::RegisterCurrent();
    return true;
}

void NetworkActions::SetGeometry3DHandler(Geometry3DHandler value) {
    geometry3DHandler = value;
}

bool NetworkActions::RequestGeometry3D(const Geometry3DRequest &request, HWND window) {
    if (geometry3DHandler)
        return geometry3DHandler(request, window);
    NetworkSession::Current().message = L"3D drawing export requires AutoCAD.";
    return false;
}

void NetworkActions::SetReportExportHandler(ReportExportHandler value) {
    reportExportHandler = value;
}

bool NetworkActions::RequestReportExport(const dsd::reports::ReportRequest &request, HWND window) {
    if (reportExportHandler)
        return reportExportHandler(request, window);
    NetworkSession::Current().message = L"Report export requires AutoCAD.";
    return false;
}

void NetworkActions::SetBranchExclusionHandler(BranchExclusionHandler value) {
    branchExclusionHandler = value;
}

bool NetworkActions::RequestBranchExclusion(const BranchExclusionRequest &request, HWND window) {
    return branchExclusionHandler && branchExclusionHandler(request, window);
}

void NetworkActions::SetMultiLevelHandler(MultiLevelHandler value) {
    multiLevelHandler = value;
}

bool NetworkActions::RequestMultiLevel(const MultiLevelRequest &request, HWND window) {
    if (multiLevelHandler)
        return multiLevelHandler(request, window);
    NetworkSession::Current().message = L"Multi-level drawing selection requires AutoCAD.";
    return false;
}
