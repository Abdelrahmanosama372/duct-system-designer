#include "application/network_analyzer.hpp"
#include "application/multi_level_drawing.hpp"
#include "application/network_duct_metadata.hpp"
#include "application/network_input_resolver.hpp"
#include "sizing/equal_friction.hpp"
#include "sizing/equal_velocity.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

namespace dsd::application {
namespace {
double xy_length(const geometry::Line &line) {
    return std::hypot(line.end.x - line.start.x, line.end.y - line.start.y);
}

auto root_segment(const DuctNetwork &network) {
    return std::find_if(network.segmented_lines_infos.begin(), network.segmented_lines_infos.end(),
                        [&](const auto &segment) { return segment.id == network.network_ids_tree.root_id; });
}
} // namespace

NetworkAnalyzer::NetworkAnalyzer(NetworkAnalysisConfig config) : config_(std::move(config)) {
    config_.validate();
}

NetworkAnalysisResult NetworkAnalyzer::analyze(const DuctNetwork &network,
                                               const NetworkAnalysisObserver &observer) const {
    using Check = NetworkAnalysisCheck;
    using State = NetworkAnalysisCheckState;
    NetworkAnalysisResult result;
    const auto report = [&](Check check, State state) {
        if (observer)
            observer(check, state);
    };
    const auto issue = [&](const std::string &id, const std::string &message) {
        result.issues.push_back({id, message});
    };
    if (network.multi_level) {
        for (const auto &riser : network.multi_level->risers)
            if (riser.connections.size() < 2 || riser.spans.size() + 1 != riser.connections.size()) {
                issue(riser.id, "Each riser requires connections on at least two levels");
                return result;
            }
        if (network.multi_level->risers.empty()) {
            issue(network.id, "Multi-level networks require at least one riser");
            return result;
        }
    }
    report(Check::DuctSegments, State::Checking);
    if (network.segmented_lines_infos.empty()) {
        issue(network.id, "The network has no duct segments");
        report(Check::DuctSegments, State::Failed);
        return result;
    }
    report(Check::DuctSegments, State::Passed);
    report(Check::RootSegment, State::Checking);
    if (!network.root || root_segment(network) == network.segmented_lines_infos.end()) {
        issue(network.id, "The network requires a valid root segment");
        report(Check::RootSegment, State::Failed);
        return result;
    }
    report(Check::RootSegment, State::Passed);
    report(Check::Topology, State::Checking);
    NetworkTopology topology;
    try {
        topology = TopologyAnalyzer{}.analyze(network);
    } catch (const std::exception &error) {
        issue(network.id, error.what());
        report(Check::Topology, State::Failed);
        return result;
    }
    report(Check::Topology, State::Passed);
    std::map<std::string, const LineInfo *> segments;
    for (const auto &segment : network.segmented_lines_infos)
        segments.emplace(segment.id, &segment);
    std::map<std::string, double> vertical_lengths;
    const auto length = [&](std::size_t i) {
        if (const auto found = vertical_lengths.find(topology.ducts[i].id); found != vertical_lengths.end())
            return found->second;
        if (const auto *vertical = std::get_if<VerticalDuctAxis>(&topology.ducts[i].axis))
            return vertical->upper_floor_mm - vertical->lower_floor_mm;
        return xy_length(segments.at(topology.ducts[i].id)->raw_line);
    };
    report(Check::TerminalCoverage, State::Checking);
    std::vector<bool> covered(topology.ducts.size());
    for (const auto &terminal : topology.air_terminals)
        if (terminal.at_duct_end)
            covered[terminal.upstream_duct] = true;
    bool coverage_ok = true;
    for (std::size_t i = 0; i < topology.ducts.size(); ++i)
        if (network.flow_source == NetworkFlowSource::AirTerminals && topology.ducts[i].children.empty() &&
            !covered[i]) {
            coverage_ok = false;
            issue(topology.ducts[i].id, "Terminal duct must end at an air terminal");
        }
    report(Check::TerminalCoverage, coverage_ok ? State::Passed : State::Failed);
    report(Check::SegmentInputs, State::Checking);
    NetworkInputResolver resolver;
    const bool flows_resolved = resolver.resolve_flows(network, topology);
    const auto sizing = config_.sizing.to_sizer_config();
    std::unique_ptr<dsd::sizing::DuctSizer> sizer;
    if (config_.sizing.method == NetworkSizingMethod::EqualFriction)
        sizer = std::make_unique<dsd::sizing::EqualFrictionDuctSizer>(sizing);
    else
        sizer = std::make_unique<dsd::sizing::EqualVelocityDuctSizer>(sizing);
    std::vector<std::optional<AnalysisDuctDimensions>> dimensions(topology.ducts.size());
    bool inputs_ok = flows_resolved;
    if (!flows_resolved)
        issue(
            network.id,
            "Air Terminals flow source requires positive finite flow on every terminal and complete terminal coverage");
    for (std::size_t i = 0; i < topology.ducts.size(); ++i) {
        const auto &duct = topology.ducts[i];
        std::optional<double> parent_width;
        if (duct.parent && dimensions[*duct.parent])
            parent_width = dimensions[*duct.parent]->width;
        try {
            dimensions[i] = resolver.resolve_dimensions(duct, *sizer, parent_width);
        } catch (const std::exception &error) {
            inputs_ok = false;
            issue(duct.id, error.what());
        }
    }
    report(Check::SegmentInputs, inputs_ok ? State::Passed : State::Failed);
    report(Check::Elevations, State::Checking);
    bool elevations_ok = true;
    std::vector<std::optional<double>> cod(topology.ducts.size());
    for (std::size_t i = 0; i < topology.ducts.size(); ++i) {
        const auto &duct = topology.ducts[i];
        if (std::holds_alternative<VerticalDuctAxis>(duct.axis))
            continue;
        const auto &values = duct_metadata(network, duct.id);
        try {
            // Validate the input even when sizing failed. BOD conversion waits for height.
            const auto value = resolver.cod_elevation(values, 0);
            const auto reference = values.find("elevation_reference");
            if (dimensions[i])
                cod[i] = resolver.cod_elevation(values, dimensions[i]->height);
            else if (reference == values.end() || reference->second == "COD")
                cod[i] = value;
        } catch (const std::exception &error) {
            elevations_ok = false;
            issue(duct.id, error.what());
        }
    }
    std::map<std::string, double> connection_cod;
    if (network.multi_level) {
        for (const auto &riser : network.multi_level->risers) {
            for (const auto &connection : riser.connections) {
                std::vector<LineInfo> local;
                const auto &level =
                    *std::find_if(network.multi_level->levels.begin(), network.multi_level->levels.end(),
                                  [&](const auto &l) { return l.level_id == connection.level_id; });
                for (const auto &segment : network.segmented_lines_infos)
                    if (std::find(level.item_ids.begin(), level.item_ids.end(), segment.id) != level.item_ids.end())
                        local.push_back(segment);
                const auto attachment =
                    connection_attachment(connection, local, network.options.connection_tolerance_mm);
                const auto found = std::find_if(topology.ducts.begin(), topology.ducts.end(),
                                                [&](const auto &d) { return d.id == attachment.first; });
                const auto index = static_cast<std::size_t>(found - topology.ducts.begin());
                if (!cod[index])
                    continue;
                connection_cod[connection.id] = *cod[index] + level.floor_elevation_mm;
                for (std::size_t i = 0; i < topology.ducts.size(); ++i)
                    if (const auto *axis = std::get_if<VerticalDuctAxis>(&topology.ducts[i].axis);
                        axis && axis->upper_connection_id == connection.id)
                        cod[i] = *cod[index] + level.floor_elevation_mm;
            }
        }
    }
    for (const auto &duct : topology.ducts)
        if (const auto *axis = std::get_if<VerticalDuctAxis>(&duct.axis);
            axis && connection_cod.contains(axis->upper_connection_id) &&
            connection_cod.contains(axis->lower_connection_id))
            vertical_lengths[duct.id] =
                connection_cod.at(axis->upper_connection_id) - connection_cod.at(axis->lower_connection_id);
    report(Check::Elevations, elevations_ok ? State::Passed : State::Failed);
    report(Check::MinimumLength, State::Checking);
    bool lengths_ok = true;
    for (std::size_t i = 0; i < topology.ducts.size(); ++i)
        if (length(i) + config_.distance_tolerance_mm < config_.minimum_segment_length_mm) {
            lengths_ok = false;
            issue(topology.ducts[i].id, "Reconstructed XY segment is shorter than " +
                                            std::to_string(config_.minimum_segment_length_mm) + " mm");
        }
    report(Check::MinimumLength, lengths_ok ? State::Passed : State::Failed);
    report(Check::ElevationTransitions, State::Checking);
    bool transitions_ok = true, dependent_inputs_missing = false;
    const auto equal = [&](double a, double b) { return std::abs(a - b) <= config_.distance_tolerance_mm; };
    for (std::size_t child = 0; child < topology.ducts.size(); ++child) {
        const auto &downstream = topology.ducts[child];
        if (!downstream.parent)
            continue;
        const auto parent = *downstream.parent;
        if (std::holds_alternative<VerticalDuctAxis>(downstream.axis) ||
            std::holds_alternative<VerticalDuctAxis>(topology.ducts[parent].axis))
            continue;
        if (!cod[parent] || !cod[child] || !dimensions[parent] || !dimensions[child]) {
            dependent_inputs_missing = true;
            continue;
        }
        const double delta = std::abs(*cod[parent] - *cod[child]);
        if (delta <= config_.distance_tolerance_mm)
            continue;
        const auto &upstream = topology.ducts[parent];
        const auto fail = [&](const std::string &reason) {
            transitions_ok = false;
            issue(upstream.id, "Connection to " + downstream.id + ": " + reason);
        };
        const double flow_tolerance = config_.flow_absolute_tolerance_cfm +
                                      config_.flow_relative_tolerance * std::max(upstream.flow, downstream.flow);
        if (upstream.flow > 0 && downstream.flow > 0 && std::abs(upstream.flow - downstream.flow) > flow_tolerance) {
            fail("different COD elevations require matching flows");
            continue;
        }
        const auto a = *dimensions[parent], b = *dimensions[child];
        if (!equal(a.width, b.width) || !equal(a.height, b.height)) {
            fail("different COD elevations require matching duct dimensions");
            continue;
        }
        const double rho = config_.inside_radius_width_ratio * a.width + a.height / 2;
        bool fits = false;
        for (const double degrees : config_.offset_angles_degrees) {
            const double angle = degrees * std::numbers::pi / 180;
            const double vertical =
                2 * rho * (1 - std::cos(angle)) + config_.minimum_offset_straight_length_mm * std::sin(angle);
            const double horizontal_per_duct =
                (2 * rho * std::sin(angle) + config_.minimum_offset_straight_length_mm * std::cos(angle)) / 2;
            if (vertical <= delta + config_.distance_tolerance_mm &&
                horizontal_per_duct <= length(parent) + config_.distance_tolerance_mm &&
                horizontal_per_duct <= length(child) + config_.distance_tolerance_mm) {
                fits = true;
                break;
            }
        }
        if (!fits)
            fail("no supported offset angle satisfies the minimum vertical and horizontal "
                 "clearances");
    }
    report(Check::ElevationTransitions, !transitions_ok            ? State::Failed
                                        : dependent_inputs_missing ? State::NotRun
                                                                   : State::Passed);
    report(Check::TerminalNeckDimensions, State::Checking);
    bool neck_dimensions_ok = true;
    for (const auto &terminal : topology.air_terminals) {
        const auto &metadata = terminal.block.metadata;
        if (!positive_metadata_value(metadata, "width") || !positive_metadata_value(metadata, "height")) {
            neck_dimensions_ok = false;
            issue(terminal.block.id, "Provide positive finite air-terminal neck width and height in mm");
        }
    }
    report(Check::TerminalNeckDimensions, neck_dimensions_ok ? State::Passed : State::Failed);
    report(Check::TerminalElevationClearance, State::Checking);
    bool terminals_ok = true, terminal_dependencies_missing = false;
    for (const auto &terminal : topology.air_terminals) {
        const auto elevation = positive_metadata_value(terminal.block.metadata, "elevation");
        if (!elevation) {
            terminals_ok = false;
            issue(terminal.block.id, "Provide a positive finite air-terminal neck elevation in mm");
            continue;
        }
        const auto i = terminal.upstream_duct;
        if (!cod[i] || !dimensions[i]) {
            terminal_dependencies_missing = true;
            continue;
        }
        const auto duct = *dimensions[i];
        const double bod = *cod[i] - duct.height / 2;
        const double required =
            config_.inside_radius_width_ratio * duct.width + config_.minimum_offset_straight_length_mm;
        if (bod - *elevation + config_.distance_tolerance_mm < required) {
            terminals_ok = false;
            issue(terminal.block.id, "Connection from " + topology.ducts[i].id +
                                         ": duct BOD minus terminal neck elevation must be at "
                                         "least R + minimum straight length");
        }
    }
    report(Check::TerminalElevationClearance, !terminals_ok                   ? State::Failed
                                              : terminal_dependencies_missing ? State::NotRun
                                                                              : State::Passed);
    return result;
}

double network_total_flow(const DuctNetwork &network) {
    return resolve_network_flows(network).root.value_or(0);
}
} // namespace dsd::application
