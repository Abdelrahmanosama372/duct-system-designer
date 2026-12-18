#pragma once
#include "pressureloss/interpolators.hpp"
#include "pressureloss/table_translator.hpp"
#include <memory>
#include <string>

namespace dsd::pressureloss {
struct TableAxis {
    std::string parameter, unit;
    std::vector<double> values;
};

struct TableDefinition {
    std::string id, data_type, method, out_of_range;
    TableAxis row, column;
    std::vector<std::vector<double>> values;
    void validate() const;
};

class TabulatedData {
public:
    virtual ~TabulatedData() = default;
    virtual double lookup(const PressureLossComponentInfo &info) const = 0;
    virtual const std::string &id() const = 0;
};

class Tabulated1D final : public TabulatedData {
public:
    Tabulated1D(TableDefinition definition, std::shared_ptr<const TableTranslator> translator);
    double lookup(const PressureLossComponentInfo &info) const override;

    const std::string &id() const override {
        return definition_.id;
    }

private:
    const TableDefinition definition_;
    const std::shared_ptr<const TableTranslator> translator_;
    LinearInterpolator interpolator_;
};

class Tabulated2D final : public TabulatedData {
public:
    Tabulated2D(TableDefinition definition, std::shared_ptr<const TableTranslator> translator);
    double lookup(const PressureLossComponentInfo &info) const override;

    const std::string &id() const override {
        return definition_.id;
    }

private:
    const TableDefinition definition_;
    const std::shared_ptr<const TableTranslator> translator_;
    BilinearInterpolator interpolator_;
};
} // namespace dsd::pressureloss
