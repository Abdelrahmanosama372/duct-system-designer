#pragma once
#include "network_test_helpers.hpp"
#include "application/multi_level_drawing.hpp"
namespace dsd::application::test {
inline DuctNetwork two_level_network() {
    auto n=draft({path("A",{{0,0},{2000,0}}),path("B",{{10000,0},{8000,0}})});
    n.name=L"Multi-level supply";
    n.segmented_lines_infos={
        {"DUCT-001",{{0,0},{2000,0}},{{"flow","500"},{"width","400"},{"height","200"},{"elevation","3000"}},{{"A",0}}},
        {"DUCT-002",{{10000,0},{8000,0}},{{"flow","500"},{"width","400"},{"height","200"},{"elevation","3000"}},{{"B",0}}}};
    n.air_terminal_blocks_infos={{"AT-001",block("F",L"Terminal",{8000,0}),
        {{"flow","500"},{"width","400"},{"height","200"},{"elevation","1000"},{"face_size","600x600"}}}};
    n.network_ids_tree.root_id="DUCT-001";
    n.multi_level=MultiLevelDefinition{
        {{"LVL-1",{"DUCT-001"},{},{},4000},{"LVL-0",{"DUCT-002","AT-001"},{},{},0}},
        {{"R-01",{{"C-001","LVL-1","B1",{{{2000,-100},{2200,-100},{2200,100},{2000,100}}}},
                  {"C-002","LVL-0","B0",{{{10000,-100},{10200,-100},{10200,100},{10000,100}}}}},
                  {{"DUCT-003","C-001","C-002",{{"flow","500"},{"width","400"},{"height","200"}}}}}}};
    return n;
}
} // namespace dsd::application::test
