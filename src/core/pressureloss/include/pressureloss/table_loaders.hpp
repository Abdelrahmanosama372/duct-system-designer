#pragma once
#include "ductsystem/types.hpp"
#include "pressureloss/tabulated_data.hpp"
#include <compare>
#include <filesystem>
#include <map>

namespace dsd::pressureloss {
struct TableSelection {
    std::string default_table;
    std::vector<std::string> optional_tables;
};

struct TableSelectionKey {
    ductsystem::SystemType system_type;
    ComponentType component_type;
    std::string role;
    auto operator<=>(const TableSelectionKey &) const = default;
};

struct PressureLossTableConfig {
    std::map<std::string, std::filesystem::path> tables;
    std::map<TableSelectionKey, TableSelection> selections;
    void validate() const;
};

class YamlTableLoader {
public:
    TableDefinition load(const std::filesystem::path &path) const;
};

class YamlTableConfigLoader {
public:
    PressureLossTableConfig load(const std::filesystem::path &path) const;
};
} // namespace dsd::pressureloss
