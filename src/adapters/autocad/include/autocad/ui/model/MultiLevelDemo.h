#pragma once
#include <array>
#include <string>
#include <vector>

// UI demonstration data only. Never passed to the application or DWG persistence.
namespace DuctUi::Demo {
struct Connection {
    std::wstring id;
    std::wstring level;
};
struct Riser {
    std::wstring name;
    std::vector<Connection> connections;
    bool expanded = true;
};
struct Level {
    std::wstring name;
    int terminals = 0, dampers = 0;
    bool expanded = true;
};
struct MultiLevel {
    std::array<std::wstring,3> levelNames{L"Ground Floor",L"First Floor",L"Second Floor"};
    std::vector<Riser> risers{
        {L"R-01",{{L"C-001",L"Ground Floor"},{L"C-002",L"First Floor"},{L"C-003",L"Second Floor"}}},
        {L"R-02",{{L"C-004",L"Ground Floor"},{L"C-005",L"Second Floor"}}}
    };
    std::vector<Level> levels{
        {L"Ground Floor",12,4},{L"First Floor",18,6},{L"Second Floor",15,5}
    };
    unsigned nextRiser = 3, nextConnection = 6;
    Connection NewConnection(std::size_t levelIndex) {
        const auto number=std::to_wstring(nextConnection++);
        return {L"C-"+std::wstring(number.size()<3?3-number.size():0,L'0')+number,
                levelNames[levelIndex%levelNames.size()]};
    }
};
}
