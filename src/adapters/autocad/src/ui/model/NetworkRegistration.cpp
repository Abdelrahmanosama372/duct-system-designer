#include "application/network_input_resolver.hpp"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
CString wide(const std::string &text) {
    return CString(std::wstring(text.begin(), text.end()).c_str());
}

double number(const CString &text, const char *label) {
    wchar_t *end = nullptr;
    const double value = std::wcstod(text.GetString(), &end);
    if (end == text.GetString() || *end || !std::isfinite(value))
        throw std::invalid_argument(std::string("Invalid sizing setting: ") + label);
    return value;
}

int integer(const CString &text, const char *label) {
    const auto value = number(text, label);
    if (value < 1 || value > (std::numeric_limits<int>::max)() || std::floor(value) != value)
        throw std::invalid_argument(std::string("Expected positive integer: ") + label);
    return static_cast<int>(value);
}

dsd::application::NetworkSizingConfiguration sizing_config(const NetworkDraft &form) {
    using namespace dsd::application;
    NetworkSizingConfiguration config;
    config.minimum_mm = integer(form.minimum, "minimum");
    config.maximum_mm = integer(form.maximum, "maximum");
    config.increment_mm = integer(form.increment, "increment");
    config.aspect_ratio = number(form.aspect, "aspect ratio");
    config.roughness_mm = number(form.roughness, "roughness");
    config.method =
        form.sizingMethod == L"Velocity" ? NetworkSizingMethod::EqualVelocity : NetworkSizingMethod::EqualFriction;
    if (config.method == NetworkSizingMethod::EqualVelocity)
        config.velocity_fpm = number(form.velocity, "velocity");
    else
        config.head_loss_in_wg_per_100ft = number(form.headLoss, "head loss");
    (void)config.to_sizer_config();
    return config;
}

std::vector<dsd::application::NetworkAnalysisIssue> sizing_diagnostics(const NetworkDraft &form,
                                                                       const std::string &id) {
    using namespace dsd::application;
    std::vector<NetworkAnalysisIssue> issues;
    const auto check = [&](const char *code, auto action) {
        try {
            action();
        } catch (const std::exception &error) {
            issues.push_back(
                {id, error.what(), code, NetworkDiagnosticSeverity::Error, NetworkDiagnosticStage::Sizing});
        }
    };
    check(NetworkDiagnosticCodes::SizingMinimum, [&] { (void)integer(form.minimum, "minimum"); });
    check(NetworkDiagnosticCodes::SizingMaximum, [&] { (void)integer(form.maximum, "maximum"); });
    check(NetworkDiagnosticCodes::SizingIncrement, [&] { (void)integer(form.increment, "increment"); });
    check(NetworkDiagnosticCodes::SizingAspect, [&] {
        if (number(form.aspect, "aspect ratio") < 1)
            throw std::invalid_argument("Maximum aspect ratio must be at least 1.0");
    });
    check(NetworkDiagnosticCodes::SizingRoughness, [&] {
        if (number(form.roughness, "roughness") < 0)
            throw std::invalid_argument("Absolute roughness must be non-negative");
    });
    if (form.sizingMethod == L"Velocity")
        check(NetworkDiagnosticCodes::SizingVelocity, [&] {
            if (number(form.velocity, "velocity") <= 0)
                throw std::invalid_argument("Required velocity must be positive");
        });
    else
        check(NetworkDiagnosticCodes::SizingHeadLoss, [&] {
            if (number(form.headLoss, "head loss") <= 0)
                throw std::invalid_argument("Required head loss must be positive");
        });
    if (issues.empty())
        check(NetworkDiagnosticCodes::SizingConfiguration, [&] { (void)sizing_config(form); });
    return issues;
}

void summarize(NetworkDraft &form, const dsd::application::DuctNetwork &network) {
    form.segmentCount.Format(L"%zu", network.segmented_lines_infos.size());
    const auto flow = dsd::application::resolve_network_flows(network).root;
    form.totalFlow = wide(dsd::application::network_flow_text(flow)) + (flow ? L" CFM" : L"");
}
} // namespace

void NetworkSession::AnalyzeCurrent() {
    auto &session = Current();
    if (session.busy || !session.network)
        throw std::invalid_argument("Select a root and finish drawing selection before analysis");
    using Presentation = NetworkAnalysisPresentation;
    auto &view = session.analysisUi;
    view = {};
    view.phase = Presentation::Phase::Running;
    session.analysis.reset();
    session.busy = true;
    session.form.status = L"Analyzing";
    session.message = L"Analyzing network...";
    // Notifications paint the actual transition immediately; there are no fake stages,
    // delay loops, nested message pumps, or calls into AutoCAD from worker threads.
    try {
        Notify();
        auto input_diagnostics = sizing_diagnostics(session.form, session.network->id);
        if (session.network->multi_level) {
            const auto &project = DuctUi::Application().project_information();
            if (project)
                try {
                    dsd::application::capture_level_snapshots(*session.network->multi_level, project->building_levels);
                } catch (const std::exception &error) {
                    input_diagnostics.push_back({session.network->id, error.what(),
                                                 dsd::application::NetworkDiagnosticCodes::LevelsInvalid,
                                                 dsd::application::NetworkDiagnosticSeverity::Error,
                                                 dsd::application::NetworkDiagnosticStage::Inputs});
                }
        }
        view.checks[Presentation::SizingConfigurationIndex] = Presentation::Check::Checking;
        Notify();
        auto network = *session.network;
        const bool sizing_failed =
            std::any_of(input_diagnostics.begin(), input_diagnostics.end(), [](const auto &issue) {
                return issue.stage == dsd::application::NetworkDiagnosticStage::Sizing;
            });
        if (!sizing_failed)
            network.sizing = sizing_config(session.form);
        view.checks[Presentation::SizingConfigurationIndex] =
            sizing_failed ? Presentation::Check::Failed : Presentation::Check::Passed;
        session.analysis = DuctUi::Application().analyze_network(
            network,
            [&](dsd::application::NetworkAnalysisCheck check, dsd::application::NetworkAnalysisCheckState state) {
                const auto index = static_cast<std::size_t>(check);
                using State = dsd::application::NetworkAnalysisCheckState;
                view.checks[index] =
                    state == State::NotRun ? Presentation::Check::NotRun
                    : state == State::Checking
                        ? Presentation::Check::Checking
                        : (state == State::Passed ? Presentation::Check::Passed : Presentation::Check::Failed);
                Notify();
            },
            input_diagnostics);
        summarize(session.form, *session.network);
        if (session.analysis->ok()) {
            view.phase = Presentation::Phase::Passed;
            view.explanation = L"Analysis completed successfully.";
            session.form.status = L"Analyzed";
            session.message = L"Analysis passed. The network can now be registered.";
        } else {
            view.phase = Presentation::Phase::Failed;
            session.form.status = L"Needs analysis";
            session.message = L"Analysis failed: ";
            for (const auto &issue : session.analysis->issues) {
                const CString detail = wide(issue.item_id) + L": " + wide(issue.message) + L".";
                if (!view.explanation.IsEmpty())
                    view.explanation += L"\n";
                view.explanation += detail;
                session.message += detail + L" ";
            }
        }
    } catch (const std::exception &error) {
        if (session.analysis)
            session.analysis->add_issue({session.network->id, error.what(),
                                         dsd::application::NetworkDiagnosticCodes::ValidationFailed,
                                         dsd::application::NetworkDiagnosticSeverity::Error,
                                         dsd::application::NetworkDiagnosticStage::ModelReadiness});
        view.phase = Presentation::Phase::Failed;
        view.explanation = wide(error.what());
        session.form.status = L"Needs analysis";
        session.message = L"Analysis failed: " + view.explanation;
        for (auto &check : view.checks)
            if (check == Presentation::Check::Checking)
                check = Presentation::Check::Failed;
    } catch (...) {
        if (session.analysis)
            session.analysis->add_issue({session.network->id, "Unable to complete network analysis",
                                         dsd::application::NetworkDiagnosticCodes::ValidationFailed,
                                         dsd::application::NetworkDiagnosticSeverity::Error,
                                         dsd::application::NetworkDiagnosticStage::ModelReadiness});
        view.phase = Presentation::Phase::Failed;
        view.explanation = L"Unable to complete network analysis.";
        session.form.status = L"Needs analysis";
        session.message = view.explanation;
        for (auto &check : view.checks)
            if (check == Presentation::Check::Checking)
                check = Presentation::Check::Failed;
    }
    if (!view.Running())
        for (auto &check : view.checks)
            if (check == Presentation::Check::Pending)
                check = Presentation::Check::NotRun;
    if (session.analysis) {
        for (std::size_t i = 0; i < session.analysis->checks.size(); ++i) {
            const auto &outcome = session.analysis->checks[i];
            using State = dsd::application::NetworkAnalysisCheckState;
            view.checks[i] = outcome.state == State::Passed   ? Presentation::Check::Passed
                             : outcome.state == State::Failed ? Presentation::Check::Failed
                                                              : Presentation::Check::NotRun;
            view.checkReasons[i] = wide(outcome.reason);
        }
        view.skippedChecks = session.analysis->skipped_checks;
        for (const auto &issue : session.analysis->issues)
            view.issues.push_back({wide(issue.item_id), wide(issue.message),
                                   issue.severity == dsd::application::NetworkDiagnosticSeverity::Warning
                                       ? Presentation::Severity::Warning
                                       : Presentation::Severity::Error,
                                   issue.code, issue.stage, issue.related_item_ids, issue.details});
    } else if (view.phase == Presentation::Phase::Failed)
        view.issues.push_back({wide(session.network->id), view.explanation, Presentation::Severity::Error,
                               dsd::application::NetworkDiagnosticCodes::ValidationFailed,
                               dsd::application::NetworkDiagnosticStage::ModelReadiness});
    session.busy = false;
    Notify();
}

void NetworkSession::RegisterCurrent() {
    auto &session = Current();
    if (!CanRegister())
        throw std::invalid_argument("Analyze the current draft successfully before registering");
    auto form = session.form;
    summarize(form, *session.network);
    form.status = L"Registered";
    auto records = Drafts();
    const auto existing =
        std::find_if(records.begin(), records.end(), [&](const auto &record) { return record.id == form.id; });
    if (existing == records.end())
        records.push_back(form);
    else
        *existing = form;
    // Revalidate in the application before accepting the complete snapshot.
    auto network = *session.network;
    network.sizing = sizing_config(form);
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
    auto copy = std::make_unique<dsd::application::DuctNetwork>(DuctUi::Application().registered_network(id));
    ResetDraft();
    auto &session = Current();
    session.form = form;
    session.form.flowSource = copy->flow_source;
    session.network = std::move(copy);
    session.editing_network_id = id;
    InvalidateAnalysis();
    session.message = L"Modifying a copy of the registered network. Analyze before registering changes.";
    Notify();
}

void NetworkSession::DeleteRegistered(const std::string &id) {
    // Resolve the ID before modifying either registry. Drawing cleanup is part of the
    // persistence transaction supplied by CommitDrawingChange.
    (void)DuctUi::Application().registered_network_record(id);
    const bool editing = Current().editing_network_id == id || (Current().network && Current().network->id == id);
    auto records = Drafts();
    std::erase_if(records, [&](const auto &form) { return dsd::application::network_item_id("NET", form.id) == id; });
    NetworkActions::CommitDrawingChange([&] {
        DuctUi::Application().delete_network(id);
        Drafts().swap(records);
    });
    // Leave the editing draft intact if drawing/NOD cleanup failed.
    if (editing)
        ResetDraft();
    Current().message = L"Network deleted. Original source lines and blocks retained.";
    Notify(true);
}
