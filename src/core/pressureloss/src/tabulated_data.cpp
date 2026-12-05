#include "pressureloss/tabulated_data.hpp"
#include <cmath>
#include <stdexcept>
namespace dsd::pressureloss {
void TableDefinition::validate() const {
    if (id.empty() || row.parameter.empty() || out_of_range != "extrapolate")
        throw std::invalid_argument(
            "Invalid table identity, axis parameter or extrapolation policy");
    validate_axis(row.values);
    if (data_type == "1d") {
        if (method != "linear" || values.size() != 1 || values[0].size() != row.values.size())
            throw std::invalid_argument("Invalid linear table definition");
    } else if (data_type == "2d") {
        validate_axis(column.values);
        if (method != "bilinear" || column.parameter.empty() || values.size() != row.values.size())
            throw std::invalid_argument("Invalid bilinear table definition");
        for (const auto &r : values)
            if (r.size() != column.values.size())
                throw std::invalid_argument("Invalid table matrix shape");
    } else
        throw std::invalid_argument("Unsupported table dimensionality");
    for (const auto &r : values)
        for (double value : r)
            if (!std::isfinite(value))
                throw std::invalid_argument("Table cells must be finite numbers");
}
Tabulated1D::Tabulated1D(TableDefinition definition,
                         std::shared_ptr<const TableTranslator> translator)
    : definition_(std::move(definition)), translator_(std::move(translator)) {
    definition_.validate();
    if (definition_.data_type != "1d" || !translator_)
        throw std::invalid_argument("Invalid 1D table or translator");
}
double Tabulated1D::lookup(const PressureLossComponentInfo &info) const {
    return interpolator_.interpolate(translator_->resolve(definition_.row.parameter, info),
                                     definition_.row.values, definition_.values[0]);
}
Tabulated2D::Tabulated2D(TableDefinition definition,
                         std::shared_ptr<const TableTranslator> translator)
    : definition_(std::move(definition)), translator_(std::move(translator)) {
    definition_.validate();
    if (definition_.data_type != "2d" || !translator_)
        throw std::invalid_argument("Invalid 2D table or translator");
}
double Tabulated2D::lookup(const PressureLossComponentInfo &info) const {
    return interpolator_.interpolate(translator_->resolve(definition_.row.parameter, info),
                                     translator_->resolve(definition_.column.parameter, info),
                                     definition_.row.values, definition_.column.values,
                                     definition_.values);
}
} // namespace dsd::pressureloss
