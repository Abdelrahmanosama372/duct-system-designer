#include "autocad/ui/model/NetworkSession.h"
#include "application/network_input_resolver.hpp"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/PropertiesSession.h"
#include <tuple>

namespace {
std::vector<HWND> listeners;

auto settings(const NetworkDraft &form) {
    return std::tie(form.name, form.system, form.flowSource, form.minimum, form.maximum, form.increment, form.aspect,
                    form.sizingMethod, form.headLoss, form.velocity, form.material, form.roughness, form.segments,
                    form.flow, form.bod, form.dimensions);
}
} // namespace

std::vector<NetworkDraft> &NetworkSession::Drafts() {
    return DuctUi::Session().networks;
}

int &NetworkSession::NextId() {
    return DuctUi::Session().next_id;
}

NetworkDraftSession &NetworkSession::Current() {
    return DuctUi::Session().draft;
}

void NetworkSession::Attach(HWND window) {
    listeners.push_back(window);
}

void NetworkSession::Detach(HWND window) {
    std::erase(listeners, window);
}

void NetworkSession::Notify(bool drawing_changed) {
    const auto windows = listeners;
    for (const auto window : windows)
        if (::IsWindow(window))
            ::SendMessage(window, WM_DSD_NETWORK_UPDATED, drawing_changed ? 1 : 0, 0);
}

void NetworkSession::PostDrawingChanged() {
    // Document reactors must not refresh controls while AutoCAD is destroying a database.
    for (const auto window : listeners)
        if (::IsWindow(window))
            ::PostMessage(window, WM_DSD_NETWORK_UPDATED, 1, 0);
}

void NetworkSession::StopNotifications() {
    for (const auto window : listeners) {
        MSG message{};
        while (::PeekMessage(&message, window, WM_DSD_NETWORK_UPDATED, WM_DSD_NETWORK_UPDATED, PM_REMOVE)) {
        }
    }
    listeners.clear();
}

void NetworkSession::RefreshFlowSummary() {
    auto &session = Current();
    if (!session.network)
        return;
    const auto flow = dsd::application::resolve_network_flows(*session.network).root;
    const auto text = dsd::application::network_flow_text(flow);
    session.form.totalFlow = CString(text.c_str()) + (flow ? L" CFM" : L"");
}

void NetworkSession::InvalidateAnalysis() {
    RefreshFlowSummary();
    Current().analysis.reset();
    auto &presentation = Current().analysisUi;
    if (presentation.Visible()) {
        presentation.phase = NetworkAnalysisPresentation::Phase::Outdated;
        presentation.checks.fill(NetworkAnalysisPresentation::Check::NotRun);
        presentation.explanation = L"Previous analysis results are no longer valid for the current draft.\nRe-analyze "
                                   L"the network to register.";
    }
    Current().form.status = L"Draft";
    Current().message = L"The draft changed. Analyze the network before registering.";
    Notify();
}

bool NetworkSession::CanRegister() {
    return !Current().busy && Current().network && Current().analysis && Current().analysis->ok() &&
           Current().analysisUi.phase == NetworkAnalysisPresentation::Phase::Passed;
}

void NetworkSession::ResetDraft() {
    Current() = NetworkDraftSession{};
    PropertiesSession::Clear();
    Notify();
}

void NetworkSession::Reset() {
    Drafts().clear();
    DuctUi::Application().clear_networks();
    ResetDraft();
    NextId() = 1;
}

void NetworkSession::UpdateForm(const NetworkDraft &form, bool copy_calculated_flows) {
    auto updated = form;
    if (Current().editing_network_id)
        updated.name = Current().form.name;
    const bool changed = settings(Current().form) != settings(updated);
    const bool mode_changed = Current().network && Current().network->flow_source != updated.flowSource;
    if (Current().network)
        dsd::application::set_network_flow_source(*Current().network, updated.flowSource, copy_calculated_flows);
    Current().form = std::move(updated);
    if (!Current().network) {
        if (changed)
            InvalidateAnalysis();
        return;
    }
    auto &network = *Current().network;
    const auto &saved = Current().form;
    network.name = {saved.name.GetString(), static_cast<std::size_t>(saved.name.GetLength())};
    using namespace dsd::application;
    network.system_type = saved.system == L"Return Air"    ? NetworkSystemType::Return
                          : saved.system == L"Exhaust Air" ? NetworkSystemType::Exhaust
                                                           : NetworkSystemType::Supply;
    network.material = saved.material == L"Stainless Steel" ? NetworkMaterial::StainlessSteel
                       : saved.material == L"Aluminum"      ? NetworkMaterial::Aluminum
                       : saved.material == L"Carbon Steel"  ? NetworkMaterial::CarbonSteel
                                                            : NetworkMaterial::GalvanizedSteel;
    if (changed)
        InvalidateAnalysis();
    if (mode_changed)
        PropertiesSession::Refresh();
}
