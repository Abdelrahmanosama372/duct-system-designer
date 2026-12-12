#pragma once
#include "application/multi_level_drawing.hpp"
#include "network_test_helpers.hpp"
namespace dsd::application::test {
inline DuctNetwork two_level_network() {
    auto n = draft({path("A", {{0, 0}, {2000, 0}}), path("B", {{10000, 0}, {8000, 0}})});
    n.name = L"Multi-level supply";
    n.segmented_lines_infos = {
        {"DUCT-001",
         {{0, 0}, {2000, 0}},
         {{"flow", "500"}, {"width", "400"}, {"height", "200"}, {"elevation", "3000"}},
         {{"A", 0}}},
        {"DUCT-002",
         {{10000, 0}, {8000, 0}},
         {{"flow", "500"}, {"width", "400"}, {"height", "200"}, {"elevation", "3000"}},
         {{"B", 0}}}};
    n.air_terminal_blocks_infos = {{"AT-001",
                                    block("F", L"Terminal", {8000, 0}),
                                    {{"flow", "500"},
                                     {"width", "400"},
                                     {"height", "200"},
                                     {"elevation", "1000"},
                                     {"face_size", "600x600"}}}};
    n.network_ids_tree.root_id = "DUCT-001";
    n.multi_level = MultiLevelDefinition{
        {{"LVL-1", {"DUCT-001"}, {}, {}, 4000}, {"LVL-0", {"DUCT-002", "AT-001"}, {}, {}, 0}},
        {{"R-01",
          {{"C-001", "LVL-1", "B1", {{{2000, -100}, {2200, -100}, {2200, 100}, {2000, 100}}}},
           {"C-002", "LVL-0", "B0", {{{10000, -100}, {10200, -100}, {10200, 100}, {10000, 100}}}}},
          {{"DUCT-003",
            "C-001",
            "C-002",
            {{"flow", "500"}, {"width", "400"}, {"height", "200"}}}}}}};
    return n;
}
inline DuctNetwork three_level_network() {
    auto n = two_level_network();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.lines.push_back(path("M", {{5000, 0}, {3000, 0}}));
    n.segmented_lines_infos.push_back(
        {"DUCT-004", {{5000, 0}, {3000, 0}}, n.segmented_lines_infos[1].metadata, {{"M", 0}}});
    auto terminal = n.air_terminal_blocks_infos[0];
    terminal.id = "AT-002";
    terminal.raw_block = block("E", L"Terminal", {3000, 0});
    terminal.metadata["flow"] = "300";
    n.air_terminal_blocks_infos.push_back(terminal);
    n.multi_level->levels.push_back({"LVL-2", {"DUCT-004", "AT-002"}, {}, {}, 2000});
    auto &riser = n.multi_level->risers[0];
    riser.connections.push_back(
        {"C-003", "LVL-2", "B2", {{{5000, -100}, {5200, -100}, {5200, 100}, {5000, 100}}}});
    riser.spans[0].lower_connection_id = "C-003";
    riser.spans.push_back({"DUCT-005", "C-003", "C-002", riser.spans[0].inputs});
    return n;
}
inline DuctNetwork network_with_fan_floor_terminal() {
    auto n = two_level_network();
    n.flow_source = NetworkFlowSource::AirTerminals;
    n.lines[0] = path("A", {{0, 0}, {1000, 0}});
    n.root = n.lines[0];
    n.segmented_lines_infos[0].raw_line.end = {1000, 0};
    n.lines.push_back(path("C", {{1000, 0}, {1000, 2000}}));
    n.lines.push_back(path("D", {{1000, 0}, {2000, 0}}));
    n.segmented_lines_infos.push_back(
        {"DUCT-004", {{1000, 0}, {1000, 2000}}, n.segmented_lines_infos[0].metadata, {{"C", 0}}});
    n.segmented_lines_infos.push_back(
        {"DUCT-005", {{1000, 0}, {2000, 0}}, n.segmented_lines_infos[0].metadata, {{"D", 0}}});
    auto terminal = n.air_terminal_blocks_infos[0];
    terminal.id = "AT-002";
    terminal.raw_block = block("E", L"Terminal", {1000, 2000});
    terminal.metadata["flow"] = "300";
    n.air_terminal_blocks_infos.push_back(terminal);
    auto &ids = n.multi_level->levels[0].item_ids;
    ids.insert(ids.end(), {"DUCT-004", "DUCT-005", "AT-002"});
    return n;
}
inline DuctNetwork two_riser_network() {
    auto n = network_with_fan_floor_terminal();
    auto &top = n.multi_level->levels[0].item_ids;
    std::erase(top, "AT-002");
    auto &terminal = n.air_terminal_blocks_infos[1];
    terminal.raw_block = block("E", L"Terminal", {9000, 4500});
    n.lines.push_back(path("G", {{9000, 2200}, {9000, 4500}}));
    n.segmented_lines_infos.push_back({"DUCT-006",
                                       {{9000, 2200}, {9000, 4500}},
                                       n.segmented_lines_infos[0].metadata,
                                       {{"G", 0}}});
    auto &bottom = n.multi_level->levels[1].item_ids;
    bottom.insert(bottom.end(), {"DUCT-006", "AT-002"});
    n.multi_level->risers.push_back(
        {"R-02",
         {{"C-004", "LVL-1", "B4", {{{900, 2000}, {1100, 2000}, {1100, 2200}, {900, 2200}}}},
          {"C-005", "LVL-0", "B5", {{{8900, 2000}, {9100, 2000}, {9100, 2200}, {8900, 2200}}}}},
         {{"DUCT-007", "C-004", "C-005", n.multi_level->risers[0].spans[0].inputs}}});
    return n;
}
} // namespace dsd::application::test
