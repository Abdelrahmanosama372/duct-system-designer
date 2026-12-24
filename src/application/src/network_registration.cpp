#include "application/application.hpp"
#include "application/network_model_builder.hpp"
#include "geometry/placement_context_manager.hpp"
#include <algorithm>
#include <cwctype>
#include <stdexcept>

namespace dsd::application {
namespace {
std::wstring name_key(const std::wstring &name) {
    auto first = std::find_if_not(name.begin(), name.end(), [](wchar_t c) { return std::iswspace(c); });
    auto last = std::find_if_not(name.rbegin(), name.rend(), [](wchar_t c) { return std::iswspace(c); }).base();
    if (first >= last)
        return {};
    std::wstring key(first, last);
    std::transform(key.begin(), key.end(), key.begin(), [](wchar_t c) { return std::towlower(c); });
    return key;
}
} // namespace

DsdApplication::PreparedNetworkRegistration
DsdApplication::prepare_network_registration(DuctNetwork network, const NetworkAnalysisObserver &observer,
                                             const std::vector<NetworkAnalysisIssue> &input_diagnostics) const {
    PreparedNetworkRegistration prepared{std::move(network), {}, {}};
    auto &draft = prepared.network;
    auto &analysis = prepared.analysis;
    for (const auto &issue : input_diagnostics)
        analysis.add_issue(issue);
    const auto report = [&](NetworkAnalysisCheckState state, std::string reason = {}) {
        analysis.record_check(NetworkAnalysisCheck::RegistrationReadiness, state, std::move(reason));
        if (observer)
            observer(NetworkAnalysisCheck::RegistrationReadiness, state);
    };
    const auto add = [&](std::string code, std::string message) {
        analysis.add_issue({draft.id, std::move(message), std::move(code), NetworkDiagnosticSeverity::Error,
                            NetworkDiagnosticStage::ModelReadiness});
    };
    // Identity checks are independent of topology, sizing and fitting construction.
    const auto key = name_key(draft.name);
    const auto existing = registered_networks_.find(draft.id);
    if (draft.id.empty() || key.empty())
        add(NetworkDiagnosticCodes::IdentityRequired, "Network ID and name are required");
    if (existing != registered_networks_.end() && existing->second.network.name != draft.name)
        add(NetworkDiagnosticCodes::NameLocked, "The name of a registered network cannot be changed");
    for (const auto &[id, saved] : registered_networks_)
        if (id != draft.id && name_key(saved.network.name) == key)
            add(NetworkDiagnosticCodes::NameDuplicate, "That network name is already registered");
    try {
        if (draft.single_level) {
            if (draft.multi_level)
                throw std::invalid_argument("Network cannot have both single and multi-level assignments");
            validate_building_levels({*draft.single_level});
        }
        if (draft.multi_level) {
            if (!project_information_)
                throw std::invalid_argument("Save building levels before analysis or registration");
            validate_multi_level_definition(*draft.multi_level, project_information_->building_levels);
            for (auto &level : draft.multi_level->levels)
                if (level.boundary_handle.empty()) {
                    const auto source = std::find_if(
                        project_information_->building_levels.begin(), project_information_->building_levels.end(),
                        [&](const auto &candidate) { return candidate.id == level.level_id; });
                    level.boundary_handle = source->boundary_handle;
                }
        }
    } catch (const std::exception &error) {
        prepared.failure = std::current_exception();
        add(NetworkDiagnosticCodes::LevelsInvalid, error.what());
        const auto independent = analyze_network_metadata(draft);
        for (const auto &issue : independent.issues)
            analysis.add_issue(issue);
        for (std::size_t i = 0; i < analysis.checks.size(); ++i)
            if (independent.checks[i].state == NetworkAnalysisCheckState::Failed)
                analysis.checks[i] = independent.checks[i];
        report(NetworkAnalysisCheckState::NotRun,
               "Building-level definitions must be valid before constructing the model");
        return prepared;
    }
    try {
        NetworkAnalysisConfig analysis_config;
        analysis_config.sizing = draft.sizing;
        const bool inputs_blocked =
            std::any_of(input_diagnostics.begin(), input_diagnostics.end(),
                        [](const auto &issue) { return issue.severity == NetworkDiagnosticSeverity::Error; });
        // Topology and explicit-dimension checks remain safe when form sizing is invalid.
        auto preliminary = inputs_blocked ? NetworkAnalyzer{}.analyze(draft, observer, false)
                                          : NetworkAnalyzer{analysis_config}.analyze(draft, observer);
        for (auto &issue : analysis.issues)
            preliminary.add_issue(std::move(issue));
        analysis = std::move(preliminary);
    } catch (const std::exception &error) {
        prepared.failure = std::current_exception();
        add(NetworkDiagnosticCodes::DuctSizing, error.what());
        const auto independent = analyze_network_metadata(draft);
        for (const auto &issue : independent.issues)
            analysis.add_issue(issue);
        for (std::size_t i = 0; i < analysis.checks.size(); ++i)
            if (independent.checks[i].state == NetworkAnalysisCheckState::Failed)
                analysis.checks[i] = independent.checks[i];
    }
    if (!analysis.ok()) {
        report(NetworkAnalysisCheckState::NotRun,
               "Correct blocking input, topology or identity errors before model construction");
        return prepared;
    }
    report(NetworkAnalysisCheckState::Checking);
    const auto settings = existing != registered_networks_.end() && existing->second.geometry_settings
                              ? *existing->second.geometry_settings
                              : GeometryOutputSettings{};
    try {
        prepared.model = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(
            draft, {settings.takeoff_length_mm, settings.reducer_length_mm, settings.elbow_inside_radius_ratio}));
        report(NetworkAnalysisCheckState::Passed);
    } catch (const geometry::PlacementFailures &failures) {
        prepared.failure = std::current_exception();
        for (const auto &failure : failures.issues)
            analysis.add_issue({failure.item_id.empty() ? draft.id : failure.item_id,
                                failure.what(),
                                failure.code,
                                NetworkDiagnosticSeverity::Error,
                                NetworkDiagnosticStage::FittingPlacement,
                                {},
                                failure.details});
        analysis.skip(NetworkAnalysisCheck::RegistrationReadiness, draft.id,
                      "Model construction stopped; checks requiring the completed model were not run");
        report(NetworkAnalysisCheckState::Failed);
    } catch (const geometry::PlacementError &failure) {
        prepared.failure = std::current_exception();
        analysis.add_issue({failure.item_id.empty() ? draft.id : failure.item_id,
                            failure.what(),
                            failure.code,
                            NetworkDiagnosticSeverity::Error,
                            NetworkDiagnosticStage::FittingPlacement,
                            {},
                            failure.details});
        analysis.skip(NetworkAnalysisCheck::RegistrationReadiness, draft.id,
                      "Model construction stopped; checks requiring the completed model were not run");
        report(NetworkAnalysisCheckState::Failed);
    } catch (const std::exception &error) {
        prepared.failure = std::current_exception();
        add(NetworkDiagnosticCodes::ModelBuild, error.what());
        analysis.skip(NetworkAnalysisCheck::RegistrationReadiness, draft.id,
                      "Model construction stopped; checks requiring the completed model were not run");
        report(NetworkAnalysisCheckState::Failed);
    }
    return prepared;
}

NetworkAnalysisResult
DsdApplication::analyze_network(const DuctNetwork &network, const NetworkAnalysisObserver &observer,
                                const std::vector<NetworkAnalysisIssue> &input_diagnostics) const {
    return prepare_network_registration(network, observer, input_diagnostics).analysis;
}

void DsdApplication::register_network(DuctNetwork network) {
    auto prepared = prepare_network_registration(std::move(network));
    if (!prepared.analysis.ok()) {
        if (prepared.failure)
            std::rethrow_exception(prepared.failure);
        const auto error =
            std::find_if(prepared.analysis.issues.begin(), prepared.analysis.issues.end(),
                         [](const auto &issue) { return issue.severity == NetworkDiagnosticSeverity::Error; });
        throw std::invalid_argument(error->item_id + ": " + error->message);
    }
    auto &draft = prepared.network;
    const auto existing = registered_networks_.find(draft.id);
    if (existing == registered_networks_.end()) {
        const auto id = draft.id;
        RegisteredNetwork record{std::move(draft), std::nullopt};
        record.model = std::move(prepared.model);
        registered_networks_.emplace(id, std::move(record));
    } else {
        using std::swap;
        swap(existing->second.network, draft);
        existing->second.generation.reset();
        existing->second.model = std::move(prepared.model);
        existing->second.missing_source_handles.clear();
        ++existing->second.revision;
    }
}

const std::map<std::string, RegisteredNetwork> &DsdApplication::registered_networks() const noexcept {
    return registered_networks_;
}

const DuctNetwork &DsdApplication::registered_network(const std::string &id) const {
    return registered_network_record(id).network;
}

const RegisteredNetwork &DsdApplication::registered_network_record(const std::string &id) const {
    const auto item = registered_networks_.find(id);
    if (item == registered_networks_.end())
        throw std::invalid_argument("Registered network not found");
    return item->second;
}

NetworkGenerationResult
DsdApplication::prepare_network_generation(const std::string &id,
                                           const ductsystem::FittingSizingConfig &fittings) const {
    const auto &record = registered_network_record(id);
    if (!record.consistent())
        throw std::invalid_argument("Network has missing source entities");
    auto model = record.model;
    if (!model || !model->matches_fittings(fittings))
        model = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(record.network, fittings));
    auto result = network_geometry_generator_.project(id, std::move(model));
    result.source_revision = record.revision;
    result.model_revision = record.model_revision;
    result.geometry_revision = record.geometry_revision + 1;
    if (record.annotation_settings)
        result.annotations = duct_annotation_factory_.create(result, *record.annotation_settings);
    return result;
}

void DsdApplication::commit_network_generation(NetworkGenerationResult result) {
    const auto &record = registered_network_record(result.network_id);
    if (result.source_revision != record.revision)
        throw std::invalid_argument("Network changed after geometry preparation; regenerate it");
    if (result.model_revision != record.model_revision)
        throw std::invalid_argument("Model settings changed after geometry preparation; regenerate it");
    if (!result.model || result.model->system != result.system || !result.system || result.geometry.empty())
        throw std::invalid_argument("Cannot publish an incomplete generation result");
    if (result.geometry_revision != record.geometry_revision + 1)
        throw std::invalid_argument("Geometry changed after preparation; regenerate it");
    auto &saved = registered_networks_.at(result.network_id);
    if (saved.model != result.model)
        ++saved.model_revision;
    result.model_revision = saved.model_revision;
    saved.model = result.model;
    registered_networks_.at(result.network_id).geometry_revision = result.geometry_revision;
    registered_networks_.at(result.network_id).generation = std::move(result);
}

void DsdApplication::clear_network_generation(const std::string &id) {
    (void)registered_network_record(id);
    registered_networks_.at(id).generation.reset();
    registered_networks_.at(id).annotation_settings.reset();
}

void DsdApplication::delete_network(const std::string &id) {
    if (registered_networks_.erase(id) == 0)
        throw std::invalid_argument("Registered network not found");
}

void DsdApplication::clear_networks() noexcept {
    registered_networks_.clear();
}

AnnotationGenerationResult DsdApplication::prepare_network_annotations(const std::string &id,
                                                                       const AnnotationSettings &settings) const {
    if (registered_network_record(id).network.multi_level)
        throw std::invalid_argument("Multi-level annotations are not available in this version");
    if (!registered_network_record(id).consistent())
        throw std::invalid_argument("Network has missing source entities");
    const auto &generation = registered_network_record(id).generation;
    if (!generation)
        throw std::invalid_argument("Generate duct geometry before generating annotations");
    return duct_annotation_factory_.create(*generation, settings);
}

void DsdApplication::commit_network_annotations(AnnotationGenerationResult result) {
    const auto &record = registered_network_record(result.network_id);
    if (!record.generation || result.source_revision != record.revision ||
        result.geometry_revision != record.geometry_revision)
        throw std::invalid_argument("Geometry changed after annotation preparation; regenerate annotations");
    result.settings.validate();
    registered_networks_.at(result.network_id).annotation_settings = result.settings;
    registered_networks_.at(result.network_id).generation->annotations = std::move(result);
}

void DsdApplication::clear_network_annotations(const std::string &id) {
    (void)registered_network_record(id);
    auto &record = registered_networks_.at(id);
    record.annotation_settings.reset();
    if (record.generation)
        record.generation->annotations.reset();
}

void GeometryOutputSettings::validate() const {
    (void)ductsystem::FittingSizingConfig{takeoff_length_mm, reducer_length_mm, elbow_inside_radius_ratio};
    if (duct_layer.empty() || (centerlines && centerline_layer.empty()))
        throw std::invalid_argument("Geometry output requires valid layer names");
}

void DsdApplication::set_geometry_output_settings(const std::string &id, GeometryOutputSettings settings) {
    (void)registered_network_record(id);
    settings.validate();
    auto &record = registered_networks_.at(id);
    if (!record.model || !record.model->matches_fittings({settings.takeoff_length_mm, settings.reducer_length_mm,
                                                          settings.elbow_inside_radius_ratio})) {
        auto replacement = std::make_shared<const NetworkModel>(
            NetworkModelBuilder{}.build(record.network, {settings.takeoff_length_mm, settings.reducer_length_mm,
                                                         settings.elbow_inside_radius_ratio}));
        record.model = std::move(replacement);
        ++record.model_revision;
        // Existing 2D output remains a snapshot until explicitly regenerated.
    }
    record.geometry_settings = std::move(settings);
}

void DsdApplication::update_source_consistency(const std::string &id, std::vector<std::string> missing_handles) {
    (void)registered_network_record(id);
    registered_networks_.at(id).missing_source_handles = std::move(missing_handles);
}

void DsdApplication::restore_networks(std::vector<RegisteredNetwork> networks) {
    std::map<std::string, RegisteredNetwork> restored;
    for (auto &record : networks) {
        if (record.network.id.empty() || !restored.emplace(record.network.id, std::move(record)).second)
            throw std::invalid_argument("Persistent network IDs must be nonempty and unique");
    }
    registered_networks_.swap(restored);
}
} // namespace dsd::application
