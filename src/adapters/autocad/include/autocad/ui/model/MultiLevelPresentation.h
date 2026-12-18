#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace DuctUi {
// A display-only projection of the current domain draft, with disclosure state.
struct MultiLevelPresentation {
    struct Connection {
        std::wstring id, level;
        bool operator==(const Connection &) const = default;
    };

    struct Riser {
        std::wstring name;
        std::vector<Connection> connections;
        bool expanded = true;
        bool operator==(const Riser &) const = default;
    };

    struct Level {
        std::wstring name;
        int terminals = 0, dampers = 0;
        bool expanded = true;
        std::string id;
        bool terminal_selected = false, damper_selected = false;
        bool operator==(const Level &) const = default;
    };

    // Connection capacity uses all project levels, independently of the visible list.
    std::size_t available_level_count = 0;
    std::vector<Riser> risers;
    std::vector<Level> levels;
    bool operator==(const MultiLevelPresentation &) const = default;
};
} // namespace DuctUi
