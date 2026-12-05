#pragma once
#include "pressureloss/table_loaders.hpp"
#include <mutex>
namespace dsd::pressureloss {
class PressureLossTablesManager {
  public:
    explicit PressureLossTablesManager(const std::filesystem::path &configuration);
    explicit PressureLossTablesManager(PressureLossTableConfig configuration);
    std::shared_ptr<const TabulatedData> table(ductsystem::SystemType system,
                                               ComponentType component, const std::string &role,
                                               const std::string &selected_table = {}) const;
    const PressureLossTableConfig &config() const { return configuration_; }

  private:
    const PressureLossTableConfig configuration_;
    const std::shared_ptr<const TableTranslator> translator_;
    mutable std::mutex mutex_;
    mutable std::map<std::string, std::shared_ptr<const TabulatedData>> cache_;
};
using PressureLossTableOverrides = std::map<std::pair<ComponentType, std::string>, std::string>;
} // namespace dsd::pressureloss
