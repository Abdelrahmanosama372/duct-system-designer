#pragma once
#include "pressureloss/component_info.hpp"
#include <string_view>
namespace dsd::pressureloss {
class TableTranslator {
  public:
    double resolve(std::string_view parameter, const PressureLossComponentInfo &info) const;
};
} // namespace dsd::pressureloss
