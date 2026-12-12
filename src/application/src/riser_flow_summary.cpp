#include "application/riser_flow_summary.hpp"
#include "application/multi_level_drawing.hpp"
#include "application/network_input_resolver.hpp"
namespace dsd::application {
std::map<std::string, std::optional<double>> riser_connection_flows(const DuctNetwork &network) {
    std::map<std::string, std::optional<double>> result;
    if (!network.multi_level)
        return result;
    for (const auto &riser : network.multi_level->risers)
        for (const auto &connection : riser.connections)
            result.emplace(connection.id, std::nullopt);
    try {
        auto topology = TopologyAnalyzer{}.analyze(network);
        if (!NetworkInputResolver{}.resolve_flows(network, topology))
            return result;
        std::vector<std::size_t> group(topology.ducts.size());
        std::map<std::size_t, double> local_flow;
        for (std::size_t i = 0; i < topology.ducts.size(); ++i) {
            const auto &duct = topology.ducts[i];
            if (std::holds_alternative<VerticalDuctAxis>(duct.axis))
                continue;
            if (duct.parent &&
                std::holds_alternative<HorizontalDuctAxis>(topology.ducts[*duct.parent].axis))
                group[i] = group[*duct.parent];
            else {
                group[i] = i;
                local_flow[i] = duct.flow;
            }
            for (auto child : duct.children)
                if (std::holds_alternative<VerticalDuctAxis>(topology.ducts[child].axis))
                    local_flow[group[i]] -= topology.ducts[child].flow;
        }
        for (const auto &riser : network.multi_level->risers) {
            for (const auto &connection : riser.connections) {
                const auto &levels = network.multi_level->levels;
                const auto &level = *std::find_if(levels.begin(), levels.end(), [&](const auto &l) {
                    return l.level_id == connection.level_id;
                });
                std::vector<LineInfo> segments;
                for (const auto &s : network.segmented_lines_infos)
                    if (std::find(level.item_ids.begin(), level.item_ids.end(), s.id) !=
                        level.item_ids.end())
                        segments.push_back(s);
                const auto attached = connection_attachment(connection, segments,
                                                            network.options.connection_tolerance_mm)
                                          .first;
                const auto duct = std::find_if(topology.ducts.begin(), topology.ducts.end(),
                                               [&](const auto &d) { return d.id == attached; });
                const auto i = static_cast<std::size_t>(duct - topology.ducts.begin());
                double flow = std::max(0.0, local_flow.at(group[i]));
                for (const auto &span : riser.spans)
                    if (span.upper_connection_id == connection.id) {
                        const auto downstream =
                            std::find_if(topology.ducts.begin(), topology.ducts.end(),
                                         [&](const auto &d) { return d.id == span.id; });
                        flow += downstream->flow;
                    }
                result.at(connection.id) = flow;
            }
        }
    } catch (const std::invalid_argument &) {
        // Incomplete drafts display unresolved summaries until selection is complete.
    }
    return result;
}
} // namespace dsd::application
