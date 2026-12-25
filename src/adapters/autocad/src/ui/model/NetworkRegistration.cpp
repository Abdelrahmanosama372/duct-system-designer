#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/ApplicationSession.h"
#include <stdexcept>
#include <cmath>
#include <limits>
#include "application/network_input_resolver.hpp"

namespace {
CString wide(const std::string& text) {
    return CString(std::wstring(text.begin(), text.end()).c_str());
}
double number(const CString& text, const char* label) {
    wchar_t* end = nullptr;
    const double value = std::wcstod(text.GetString(), &end);
    if (end == text.GetString() || *end || !std::isfinite(value))
        throw std::invalid_argument(std::string("Invalid sizing setting: ") + label);
    return value;
}
int integer(const CString& text, const char* label) {
    const auto value = number(text, label);
    if (value < 1 || value > (std::numeric_limits<int>::max)() || std::floor(value) != value)
        throw std::invalid_argument(std::string("Expected positive integer: ") + label);
    return static_cast<int>(value);
}
dsd::application::NetworkSizingConfiguration sizing_config(const NetworkDraft& form) {
    using namespace dsd::application;
    NetworkSizingConfiguration config;
    config.minimum_mm = integer(form.minimum, "minimum");
    config.maximum_mm = integer(form.maximum, "maximum");
    config.increment_mm = integer(form.increment, "increment");
    config.aspect_ratio = number(form.aspect, "aspect ratio");
    config.roughness_mm = number(form.roughness, "roughness");
    config.method = form.sizingMethod == L"Velocity" ? NetworkSizingMethod::EqualVelocity
                                                         : NetworkSizingMethod::EqualFriction;
    if (config.method == NetworkSizingMethod::EqualVelocity)
        config.velocity_fpm = number(form.velocity, "velocity");
    else config.head_loss_in_wg_per_100ft = number(form.headLoss, "head loss");
    (void)config.to_sizer_config();
    return config;
}
void summarize(NetworkDraft& form, const dsd::application::DuctNetwork& network) {
    form.segmentCount.Format(L"%zu", network.segmented_lines_infos.size());
    const auto flow=dsd::application::resolve_network_flows(network).root;
    form.totalFlow=wide(dsd::application::network_flow_text(flow))+(flow?L" CFM":L"");
}
} // namespace
void NetworkSession::AnalyzeCurrent() {
    auto& session=Current();
    if(session.busy || !session.network)
        throw std::invalid_argument("Select a root and finish drawing selection before analysis");
    using Presentation=NetworkAnalysisPresentation;
    auto& view=session.analysisUi;
    view={};view.phase=Presentation::Phase::Running;
    session.analysis.reset();session.busy=true;
    session.form.status=L"Analyzing";session.message=L"Analyzing network...";
    // Notifications paint the actual transition immediately; there are no fake stages,
    // delay loops, nested message pumps, or calls into AutoCAD from worker threads.
    try {
        Notify();
        if (session.network->multi_level) {
            const auto& project = DuctUi::Application().project_information();
            if (!project) throw std::invalid_argument("Save building levels before analysis");
            dsd::application::capture_level_snapshots(*session.network->multi_level,
                                                     project->building_levels);
        }
        session.network->sizing = sizing_config(session.form);
        session.network->damper_configuration = DamperConfiguration(session.form);
        session.analysis=DuctUi::Application().analyze_network(*session.network,
            [&](dsd::application::NetworkAnalysisCheck check,dsd::application::NetworkAnalysisCheckState state) {
                const auto index=static_cast<std::size_t>(check);
                using State=dsd::application::NetworkAnalysisCheckState;
                view.checks[index]=state==State::NotRun?Presentation::Check::NotRun:state==State::Checking?Presentation::Check::Checking:
                    (state==State::Passed?Presentation::Check::Passed:Presentation::Check::Failed);
                Notify();
            });
        summarize(session.form,*session.network);
        if(session.analysis->ok()) {
            view.checks[Presentation::SizingConfigurationIndex]=Presentation::Check::Checking;Notify();
            try {
                // Validate the same settings used during registration. Actual duct sizing
                // remains in geometry generation; it must not be reported as completed here.
                (void)sizing_config(session.form);
                view.checks[Presentation::SizingConfigurationIndex]=Presentation::Check::Passed;
            } catch(const std::exception& error) {
                view.checks[Presentation::SizingConfigurationIndex]=Presentation::Check::Failed;
                throw;
            }
            view.phase=Presentation::Phase::Passed;
            view.explanation=L"Analysis completed successfully.";
            session.form.status=L"Analyzed";
            session.message=L"Analysis passed. The network can now be registered.";
        } else {
            view.phase=Presentation::Phase::Failed;
            session.form.status=L"Needs analysis";
            session.message=L"Analysis failed: ";
            for(const auto& issue:session.analysis->issues) {
                const CString detail=wide(issue.item_id)+L": "+wide(issue.message)+L".";
                if(!view.explanation.IsEmpty())view.explanation+=L"\n";
                view.explanation+=detail;session.message+=detail+L" ";
            }
        }
    } catch(const std::exception& error) {
        view.phase=Presentation::Phase::Failed;
        view.explanation=wide(error.what());session.form.status=L"Needs analysis";
        session.message=L"Analysis failed: "+view.explanation;
        for(auto& check:view.checks)if(check==Presentation::Check::Checking)check=Presentation::Check::Failed;
    } catch(...) {
        view.phase=Presentation::Phase::Failed;
        view.explanation=L"Unable to complete network analysis.";
        session.form.status=L"Needs analysis";session.message=view.explanation;
        for(auto& check:view.checks)if(check==Presentation::Check::Checking)check=Presentation::Check::Failed;
    }
    if(!view.Running())for(auto& check:view.checks)
        if(check==Presentation::Check::Pending)check=Presentation::Check::NotRun;
    session.busy=false;Notify();
}
void NetworkSession::RegisterCurrent() {
    auto& session = Current();
    if (!CanRegister())
        throw std::invalid_argument("Analyze the current draft successfully before registering");
    auto form = session.form;
    summarize(form, *session.network);
    form.status = L"Registered";
    auto records = Drafts();
    const auto existing = std::find_if(records.begin(), records.end(),
                                       [&](const auto& record) { return record.id == form.id; });
    if (existing == records.end())
        records.push_back(form);
    else
        *existing = form;
    // Revalidate in the application before accepting the complete snapshot.
    auto network = *session.network;
    network.sizing = sizing_config(form);
    network.damper_configuration = DamperConfiguration(form);
    NetworkActions::CommitDrawingChange([&] {
        DuctUi::Application().register_network(std::move(network));
        Drafts().swap(records);
    });
    ResetDraft();
    session.message = L"Network registered. Select a root to start another network.";
    Notify();
}
void NetworkSession::EditRegistered(size_t index) {
    if (Current().busy)
        throw std::invalid_argument("Finish drawing selection before modifying a network");
    const auto form = Drafts().at(index);
    const auto id = dsd::application::network_item_id("NET", static_cast<std::size_t>(form.id));
    auto copy = std::make_unique<dsd::application::DuctNetwork>(
        DuctUi::Application().registered_network(id));
    ResetDraft();
    auto& session = Current();
    session.form = form;
    session.form.flowSource=copy->flow_source;
    if (copy->damper_configuration) {
        session.form.damperType =
            copy->damper_configuration->type == dsd::ductsystem::DamperType::Motorized ? L"Motorized" : L"Manual";
        session.form.useNMinusOneDamperArrangement = copy->damper_configuration->n_minus_one;
        session.form.damperBodyLengthMm = copy->damper_configuration->body_length_mm;
    }
    session.network = std::move(copy);
    session.editing_network_id = id;
    InvalidateAnalysis();
    session.message =
        L"Modifying a copy of the registered network. Analyze before registering changes.";
    Notify();
}
void NetworkSession::DeleteRegistered(const std::string& id) {
    // Resolve the ID before modifying either registry. Drawing cleanup is part of the
    // persistence transaction supplied by CommitDrawingChange.
    (void)DuctUi::Application().registered_network_record(id);
    const bool editing = Current().editing_network_id == id ||
        (Current().network && Current().network->id == id);
    auto records = Drafts();
    std::erase_if(records, [&](const auto& form) {
        return dsd::application::network_item_id("NET", form.id) == id;
    });
    NetworkActions::CommitDrawingChange([&] {
        DuctUi::Application().delete_network(id);
        Drafts().swap(records);
    });
    // Leave the editing draft intact if drawing/NOD cleanup failed.
    if (editing) ResetDraft();
    Current().message = L"Network deleted. Original source lines and blocks retained.";
    Notify(true);
}
