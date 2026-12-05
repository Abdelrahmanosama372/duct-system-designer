#include "pressureloss/table_loaders.hpp"
#include <set>
#include <yaml-cpp/yaml.h>
namespace dsd::pressureloss {
namespace {
TableAxis axis(const YAML::Node &node) {
    return {node["name"].as<std::string>(), node["unit"].as<std::string>(),
            node["values"].as<std::vector<double>>()};
}
void version(const YAML::Node &root) {
    if (root["schema_version"].as<int>() != 1)
        throw std::invalid_argument("Unsupported pressure-loss YAML schema");
}
ComponentType component_type(const std::string &value) {
    if (value == "elbow")
        return ComponentType::Elbow;
    if (value == "reducer")
        return ComponentType::Reducer;
    if (value == "shoe_takeoff")
        return ComponentType::ShoeTakeoff;
    throw std::invalid_argument("Unknown configured pressure-loss component: " + value);
}
ductsystem::SystemType system_type(const std::string &value) {
    if (value == "supply")
        return ductsystem::SystemType::Supply;
    throw std::invalid_argument("Only supply pressure-loss tables are supported");
}
} // namespace
TableDefinition YamlTableLoader::load(const std::filesystem::path &path) const {
    try {
        const auto root = YAML::LoadFile(path.string());
        version(root);
        const auto table = root["table"];
        TableDefinition result;
        result.id = table["id"].as<std::string>();
        result.data_type = table["data_type"].as<std::string>();
        result.method = table["interpolation"]["method"].as<std::string>();
        result.out_of_range = table["interpolation"]["out_of_range"].as<std::string>();
        if (table["quantity"]["unit"].as<std::string>() != "dimensionless")
            throw std::invalid_argument("Pressure-loss table output must be dimensionless");
        if (result.data_type == "1d") {
            result.row = axis(table["axis"]);
            result.values = {table["values"].as<std::vector<double>>()};
        } else if (result.data_type == "2d") {
            result.row = axis(table["axes"]["row"]);
            result.column = axis(table["axes"]["column"]);
            result.values = table["values"].as<std::vector<std::vector<double>>>();
        } else
            throw std::invalid_argument("Unsupported table dimensionality");
        result.validate();
        return result;
    } catch (const std::exception &error) {
        throw std::invalid_argument(path.string() + ": " + error.what());
    }
}
void PressureLossTableConfig::validate() const {
    if (tables.empty() || selections.empty())
        throw std::invalid_argument("Pressure-loss table configuration is empty");
    for (const auto &[id, path] : tables)
        if (id.empty() || path.empty())
            throw std::invalid_argument("Invalid configured table ID or path");
    for (const auto &[key, value] : selections) {
        if (key.system_type != ductsystem::SystemType::Supply || key.role.empty() ||
            !tables.contains(value.default_table))
            throw std::invalid_argument("Invalid pressure-loss default selection");
        std::set<std::string> seen{value.default_table};
        for (const auto &id : value.optional_tables)
            if (!tables.contains(id) || !seen.insert(id).second)
                throw std::invalid_argument("Unknown or duplicate optional table: " + id);
    }
}
PressureLossTableConfig YamlTableConfigLoader::load(const std::filesystem::path &path) const {
    try {
        const auto root = YAML::LoadFile(path.string());
        version(root);
        PressureLossTableConfig result;
        if (!root["tables"].IsMap() || !root["selections"].IsSequence())
            throw std::invalid_argument("Expected tables mapping and selections sequence");
        for (const auto &entry : root["tables"]) {
            const auto id = entry.first.as<std::string>();
            if (!result.tables.emplace(id, path.parent_path() / entry.second.as<std::string>())
                     .second)
                throw std::invalid_argument("Duplicate table ID: " + id);
        }
        for (const auto &entry : root["selections"]) {
            TableSelectionKey key{system_type(entry["system_type"].as<std::string>()),
                                  component_type(entry["component_type"].as<std::string>()),
                                  entry["role"].as<std::string>()};
            TableSelection selection{entry["default_table"].as<std::string>(),
                                     entry["optional_tables"].as<std::vector<std::string>>()};
            if (!result.selections.emplace(std::move(key), std::move(selection)).second)
                throw std::invalid_argument("Duplicate pressure-loss selection");
        }
        result.validate();
        return result;
    } catch (const std::exception &error) {
        throw std::invalid_argument(path.string() + ": " + error.what());
    }
}
} // namespace dsd::pressureloss
