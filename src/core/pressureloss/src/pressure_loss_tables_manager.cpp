#include "pressureloss/pressure_loss_tables_manager.hpp"
#include <algorithm>

namespace dsd::pressureloss {
PressureLossTablesManager::PressureLossTablesManager(const std::filesystem::path &path)
    : PressureLossTablesManager(YamlTableConfigLoader{}.load(path)) {
}

PressureLossTablesManager::PressureLossTablesManager(PressureLossTableConfig config)
    : configuration_(std::move(config)), translator_(std::make_shared<const TableTranslator>()) {
    configuration_.validate();
}

std::shared_ptr<const TabulatedData> PressureLossTablesManager::table(ductsystem::SystemType system,
                                                                      ComponentType component, const std::string &role,
                                                                      const std::string &selected) const {
    if (system != ductsystem::SystemType::Supply)
        throw std::invalid_argument("Pressure-loss calculation supports supply systems only");
    const auto found = configuration_.selections.find({system, component, role});
    if (found == configuration_.selections.end())
        throw std::invalid_argument("No table selection configured for role: " + role);
    const auto &selection = found->second;
    const auto &id = selected.empty() ? selection.default_table : selected;
    if (id != selection.default_table && std::find(selection.optional_tables.begin(), selection.optional_tables.end(),
                                                   id) == selection.optional_tables.end())
        throw std::invalid_argument("Table is not an allowed selection for role " + role + ": " + id);
    const std::lock_guard lock(mutex_);
    if (const auto cached = cache_.find(id); cached != cache_.end())
        return cached->second;
    auto definition = YamlTableLoader{}.load(configuration_.tables.at(id));
    if (definition.id != id)
        throw std::invalid_argument("Loaded table ID does not match selection: " + id);
    std::shared_ptr<const TabulatedData> table;
    if (definition.data_type == "1d")
        table = std::make_shared<const Tabulated1D>(std::move(definition), translator_);
    else
        table = std::make_shared<const Tabulated2D>(std::move(definition), translator_);
    cache_.emplace(id, table);
    return table;
}
} // namespace dsd::pressureloss
