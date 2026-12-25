#include "application/application.hpp"
#include "application/network_model_builder.hpp"
#include <algorithm>
#include <cwctype>
#include <stdexcept>

namespace dsd::application {
namespace {
std::wstring name_key(const std::wstring &name) {
    auto first =
        std::find_if_not(name.begin(), name.end(), [](wchar_t c) { return std::iswspace(c); });
    auto last = std::find_if_not(name.rbegin(), name.rend(), [](wchar_t c) {
                    return std::iswspace(c);
                }).base();
    if (first >= last)
        return {};
    std::wstring key(first, last);
    std::transform(key.begin(), key.end(), key.begin(), [](wchar_t c) { return std::towlower(c); });
    return key;
}
} // namespace
NetworkAnalysisResult DsdApplication::analyze_network(const DuctNetwork &network,
    const NetworkAnalysisObserver& observer) const {
    if (network.multi_level) {
        try {
            if (!project_information_)throw std::invalid_argument("Save building levels before analysis");
            validate_multi_level_definition(*network.multi_level,project_information_->building_levels);
        } catch (const std::exception& error) {
            NetworkAnalysisResult result;
            result.issues.push_back({network.id,error.what()});
            return result;
        }
    }
    auto result = network_analyzer_.analyze(network, observer);
    if (!network.damper_configuration)
        return result;
    using Check = NetworkAnalysisCheck;
    using State = NetworkAnalysisCheckState;
    if (!result.ok()) {
        if (observer)
            observer(Check::DamperPlacement, State::NotRun);
        return result;
    }
    if (observer)
        observer(Check::DamperPlacement, State::Checking);
    try {
        auto settings = GeometryOutputSettings{};
        if (const auto saved = registered_networks_.find(network.id);
            saved != registered_networks_.end() && saved->second.geometry_settings)
            settings = *saved->second.geometry_settings;
        (void)NetworkModelBuilder{}.build(
            network, {settings.takeoff_length_mm, settings.reducer_length_mm, settings.elbow_inside_radius_ratio},
            damper_tables_.get());
        if (observer)
            observer(Check::DamperPlacement, State::Passed);
    } catch (const std::exception &e) {
        std::string message = e.what(), owner = network.id;
        const auto separator = message.find(": ");
        if (separator != std::string::npos &&
            (message.starts_with("DUCT-") || message.starts_with("AT-") || message.starts_with("DMP-"))) {
            owner = message.substr(0, separator);
            message.erase(0, separator + 2);
        }
        result.issues.push_back({owner, message});
        if (observer)
            observer(Check::DamperPlacement, State::Failed);
    }
    return result;
}
void DsdApplication::register_network(DuctNetwork network) {
    if (network.multi_level) {
        if (!project_information_)throw std::invalid_argument("Save building levels before registration");
        validate_multi_level_definition(*network.multi_level,project_information_->building_levels);
        for (auto& level : network.multi_level->levels)
            if (level.boundary_handle.empty()) {
                const auto source = std::find_if(project_information_->building_levels.begin(),
                    project_information_->building_levels.end(),
                    [&](const auto& candidate) { return candidate.id == level.level_id; });
                level.boundary_handle = source->boundary_handle;
            }
    }
    const auto key = name_key(network.name);
    if (network.id.empty() || key.empty())
        throw std::invalid_argument("Network ID and name are required");
    const auto analysis = analyze_network(network);
    (void)network.sizing.to_sizer_config();
    if (!analysis.ok())
        throw std::invalid_argument(analysis.issues.front().item_id + ": " +
                                    analysis.issues.front().message);
    const auto existing = registered_networks_.find(network.id);
    if (existing != registered_networks_.end() && existing->second.network.name != network.name)
        throw std::invalid_argument("The name of a registered network cannot be changed");
    for (const auto &[id, saved] : registered_networks_)
        if (id != network.id && name_key(saved.network.name) == key)
            throw std::invalid_argument("That network name is already registered");
    const auto settings =
        existing != registered_networks_.end() && existing->second.geometry_settings
            ? *existing->second.geometry_settings
            : GeometryOutputSettings{};
    auto model = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(
        network, {settings.takeoff_length_mm, settings.reducer_length_mm, settings.elbow_inside_radius_ratio},
        damper_tables_.get()));
    if (existing == registered_networks_.end()) {
        const auto id = network.id;
        RegisteredNetwork record{std::move(network), std::nullopt};
        record.model = std::move(model);
        registered_networks_.emplace(id, std::move(record));
    } else {
        using std::swap;
        swap(existing->second.network, network);
        existing->second.generation.reset();
        existing->second.model = std::move(model);
        existing->second.missing_source_handles.clear();
        ++existing->second.revision;
    }
}
const std::map<std::string, RegisteredNetwork> &
DsdApplication::registered_networks() const noexcept {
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
        model = std::make_shared<const NetworkModel>(
            NetworkModelBuilder{}.build(record.network, fittings, damper_tables_.get()));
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
        throw std::invalid_argument(
            "Model settings changed after geometry preparation; regenerate it");
    if (!result.model || result.model->system != result.system || !result.system ||
        result.geometry.empty())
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
void DsdApplication::delete_network(const std::string& id) {
    if (registered_networks_.erase(id) == 0)
        throw std::invalid_argument("Registered network not found");
}
void DsdApplication::clear_networks() noexcept { registered_networks_.clear(); }
AnnotationGenerationResult
DsdApplication::prepare_network_annotations(const std::string &id,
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
        throw std::invalid_argument(
            "Geometry changed after annotation preparation; regenerate annotations");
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
    (void)ductsystem::FittingSizingConfig{takeoff_length_mm, reducer_length_mm,
                                          elbow_inside_radius_ratio};
    if (duct_layer.empty() || (centerlines && centerline_layer.empty()))
        throw std::invalid_argument("Geometry output requires valid layer names");
}
void DsdApplication::set_geometry_output_settings(const std::string &id,
                                                  GeometryOutputSettings settings) {
    (void)registered_network_record(id);
    settings.validate();
    auto &record = registered_networks_.at(id);
    if (!record.model ||
        !record.model->matches_fittings({settings.takeoff_length_mm, settings.reducer_length_mm,
                                         settings.elbow_inside_radius_ratio})) {
        auto replacement = std::make_shared<const NetworkModel>(NetworkModelBuilder{}.build(
            record.network,
            {settings.takeoff_length_mm, settings.reducer_length_mm, settings.elbow_inside_radius_ratio},
            damper_tables_.get()));
        record.model = std::move(replacement);
        ++record.model_revision;
        // Existing 2D output remains a snapshot until explicitly regenerated.
    }
    record.geometry_settings = std::move(settings);
}
void DsdApplication::update_source_consistency(const std::string &id,
                                               std::vector<std::string> missing_handles) {
    (void)registered_network_record(id);
    registered_networks_.at(id).missing_source_handles = std::move(missing_handles);
}
void DsdApplication::restore_networks(std::vector<RegisteredNetwork> networks) {
    std::map<std::string, RegisteredNetwork> restored;
    for (auto &record : networks) {
        if (record.network.id.empty() ||
            !restored.emplace(record.network.id, std::move(record)).second)
            throw std::invalid_argument("Persistent network IDs must be nonempty and unique");
    }
    registered_networks_.swap(restored);
}
} // namespace dsd::application
