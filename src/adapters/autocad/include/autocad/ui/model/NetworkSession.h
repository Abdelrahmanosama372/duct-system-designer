#pragma once
#include "application/duct_network.hpp"
#include "application/network_analyzer.hpp"
#include "autocad/ui/platform/Mfc.h"
#include "autocad/ui/model/NetworkAnalysisPresentation.h"

struct NetworkDraft {
    CString name, system = L"Supply Air";
    dsd::application::NetworkFlowSource flowSource=dsd::application::NetworkFlowSource::AirTerminals;
    CString minimum = L"100", maximum = L"2000", increment = L"25", aspect = L"2.0";
    CString sizingMethod = L"Equal Friction", headLoss = L"0.1", velocity = L"1000";
    CString damperType = L"Manual";
    bool useNMinusOneDamperArrangement = false;
    CString material = L"Galvanized Steel", roughness = L"0.21336";
    bool segments = true, flow = false, bod = false, dimensions = false;
    bool visualizationVisible = true;
    CString segmentCount = L"--", totalFlow = L"--", status = L"Configured";
    int id = 0;
    double damperBodyLengthMm = 150;
};
struct NetworkDraftSession {
    NetworkDraft form;
    std::unique_ptr<dsd::application::DuctNetwork> network;
    std::optional<dsd::application::NetworkAnalysisResult> analysis;
    NetworkAnalysisPresentation analysisUi;
    std::optional<std::string> editing_network_id;
    bool busy = false;
    CString message = L"Select a root line or straight polyline to discover a network.";
};
namespace NetworkSession {
inline dsd::application::NetworkDamperConfiguration DamperConfiguration(const NetworkDraft &form) {
    return {form.damperType == L"Motorized" ? dsd::ductsystem::DamperType::Motorized
                                            : dsd::ductsystem::DamperType::Manual,
            form.useNMinusOneDamperArrangement, form.damperBodyLengthMm};
}
std::vector<NetworkDraft>& Drafts();
int& NextId();
NetworkDraftSession& Current();
void UpdateForm(const NetworkDraft& form, bool copy_calculated_flows=false);
void RefreshFlowSummary();
void Attach(HWND window);
void Detach(HWND window);
void Notify(bool drawing_changed = false);
void PostDrawingChanged();
void StopNotifications();
void InvalidateAnalysis();
bool CanRegister();
void AnalyzeCurrent();
void RegisterCurrent();
void EditRegistered(size_t index);
void DeleteRegistered(const std::string& id);
void ResetDraft();
void Reset();
} // namespace NetworkSession
