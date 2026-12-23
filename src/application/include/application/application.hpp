#pragma once

#include "application/duct_network.hpp"
#include "application/multi_level_drawing.hpp"
#include "application/network_3d_generator.hpp"
#include "application/network_analyzer.hpp"
#include "application/network_discovery.hpp"
#include "application/network_geometry_generator.hpp"
#include "application/network_pressure_loss.hpp"
#include "application/network_segmentor.hpp"
#include "application/project_information.hpp"
#include "application/visualization_rectangle_factory.hpp"
#include "application/visualization_text_factory.hpp"
#include <exception>
#include <optional>

namespace dsd::application {

class DsdApplication {
public:
    void register_project_information(ProjectInformation information);
    [[nodiscard]] const std::optional<ProjectInformation> &project_information() const noexcept;
    void clear_project_information() noexcept;

    [[nodiscard]] std::vector<SourcePath> discover_connected_lines(const SourcePath &root,
                                                                   const std::vector<SourcePath> &candidates,
                                                                   const NetworkProcessingOptions &options = {}) const;
    [[nodiscard]] DuctNetwork prepare_network(DuctNetwork draft, const std::vector<geometry::Block> &blocks,
                                              const std::vector<LevelBoundary> &boundaries = {}) const;
    [[nodiscard]] NetworkAnalysisResult
    analyze_network(const DuctNetwork &network, const NetworkAnalysisObserver &observer = {},
                    const std::vector<NetworkAnalysisIssue> &input_diagnostics = {}) const;
    [[nodiscard]] std::vector<VisualizationText>
    create_visualization_texts(const DuctNetwork &network, const VisualizationTextFields &fields) const;
    [[nodiscard]] BranchExclusionSummary describe_network_branch(const DuctNetwork &network,
                                                                 const std::string &segment_id) const;
    [[nodiscard]] DuctNetwork exclude_network_branch(DuctNetwork network, const std::string &segment_id) const;
    void register_network(DuctNetwork network);
    void delete_network(const std::string &id);
    [[nodiscard]] const std::map<std::string, RegisteredNetwork> &registered_networks() const noexcept;
    [[nodiscard]] const DuctNetwork &registered_network(const std::string &id) const;
    [[nodiscard]] const RegisteredNetwork &registered_network_record(const std::string &id) const;
    [[nodiscard]] NetworkGenerationResult
    prepare_network_generation(const std::string &id, const ductsystem::FittingSizingConfig &fittings) const;
    void commit_network_generation(NetworkGenerationResult result);
    void clear_network_generation(const std::string &id);
    [[nodiscard]] AnnotationGenerationResult prepare_network_annotations(const std::string &id,
                                                                         const AnnotationSettings &settings) const;
    void commit_network_annotations(AnnotationGenerationResult result);
    void clear_network_annotations(const std::string &id);
    [[nodiscard]] Model3DExport prepare_3d_export(const std::vector<std::string> &networks,
                                                  const Model3DContent &content = {}) const;
    [[nodiscard]] NetworkPressureLossResult
    calculate_network_pressure_loss(const std::string &id, const pressureloss::PressureLossTablesManager &tables,
                                    pressureloss::PressureLossTableOverrides overrides = {}) const;
    void clear_networks() noexcept;
    void restore_networks(std::vector<RegisteredNetwork> networks);
    void set_geometry_output_settings(const std::string &id, GeometryOutputSettings settings);
    void update_source_consistency(const std::string &id, std::vector<std::string> missing_handles);

private:
    struct PreparedNetworkRegistration {
        DuctNetwork network;
        NetworkAnalysisResult analysis;
        std::shared_ptr<const NetworkModel> model;
        std::exception_ptr failure;
    };

    [[nodiscard]] PreparedNetworkRegistration
    prepare_network_registration(DuctNetwork network, const NetworkAnalysisObserver &observer = {},
                                 const std::vector<NetworkAnalysisIssue> &input_diagnostics = {}) const;

    NetworkDiscovery network_discovery_;
    NetworkSegmentor network_segmentor_;
    VisualizationRectangleFactory visualization_rectangle_factory_;
    VisualizationTextFactory visualization_text_factory_;
    std::optional<ProjectInformation> project_information_;
    NetworkGeometryGenerator network_geometry_generator_;
    DuctAnnotationFactory duct_annotation_factory_;
    std::map<std::string, RegisteredNetwork> registered_networks_;
};

} // namespace dsd::application
