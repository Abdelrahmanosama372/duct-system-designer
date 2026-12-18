#pragma once
#include "application/application.hpp"
#include <algorithm>
#include <gtest/gtest.h>

namespace dsd::application::test {
inline SourcePath path(std::string id, std::vector<geometry::Point> vertices, std::wstring layer = L"Ducts") {
    return {std::move(id), std::move(layer), std::move(vertices)};
}

inline geometry::Block block(std::string id, std::wstring name, geometry::Point insertion) {
    return {std::move(id),
            std::move(name),
            insertion,
            {{insertion.x - 20, insertion.y - 10}, {insertion.x + 20, insertion.y + 10}}};
}

inline DuctNetwork draft(std::vector<SourcePath> lines) {
    DuctNetwork result;
    // These fixtures supply duct inputs explicitly; terminal-flow tests opt in.
    result.flow_source = NetworkFlowSource::ManualDuctFlows;
    result.id = "NET-001";
    result.root = lines.front();
    result.lines = std::move(lines);
    return result;
}

inline void expect_xy(const geometry::Point &point, double x, double y) {
    EXPECT_NEAR(point.x, x, 1e-7);
    EXPECT_NEAR(point.y, y, 1e-7);
    EXPECT_EQ(point.z, 0);
}

// Geometry/persistence fixtures can represent previously saved networks. Their tests
// exercise those services independently of the current registration prerequisites.
inline void restore_network_fixture(DsdApplication &app, DuctNetwork network) {
    for (auto &segment : network.segmented_lines_infos) {
        segment.metadata.try_emplace("elevation", "3000");
        segment.metadata.try_emplace("elevation_reference", "COD");
    }
    for (auto &terminal : network.air_terminal_blocks_infos)
        terminal.metadata.try_emplace("elevation", "1000");
    app.restore_networks({RegisteredNetwork{std::move(network), std::nullopt}});
}

inline void supply_registration_inputs(DuctNetwork &network) {
    for (auto &segment : network.segmented_lines_infos) {
        segment.metadata["elevation"] = "3000";
        segment.metadata["elevation_reference"] = "COD";
    }
    const auto topology = TopologyAnalyzer{}.analyze(network);
    for (const auto &duct : topology.ducts) {
        if (!duct.children.empty())
            continue;
        const bool covered =
            std::any_of(topology.air_terminals.begin(), topology.air_terminals.end(), [&](const auto &terminal) {
                return terminal.at_duct_end && terminal.upstream_duct == static_cast<std::size_t>(duct.component_id);
            });
        if (!covered)
            network.air_terminal_blocks_infos.push_back(
                {network_item_id("AT", network.air_terminal_blocks_infos.size() + 1),
                 block("fixture-terminal-" + duct.id, L"Terminal", duct.line.end),
                 {{"flow", "0"}, {"elevation", "1000"}}});
    }
    for (auto &terminal : network.air_terminal_blocks_infos) {
        terminal.metadata.try_emplace("elevation", "1000");
        terminal.metadata.try_emplace("width", "200");
        terminal.metadata.try_emplace("height", "150");
    }
}
} // namespace dsd::application::test
