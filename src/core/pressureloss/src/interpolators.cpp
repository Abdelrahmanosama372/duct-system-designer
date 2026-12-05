#include "pressureloss/interpolators.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace dsd::pressureloss {
void validate_axis(const std::vector<double> &axis) {
    if (axis.size() < 2)
        throw std::invalid_argument("Table axis requires at least two values");
    for (std::size_t i = 0; i < axis.size(); ++i)
        if (!std::isfinite(axis[i]) || (i && axis[i] <= axis[i - 1]))
            throw std::invalid_argument("Table axes must be finite and strictly increasing");
}
namespace {
std::size_t interval(double x, const std::vector<double> &axis) {
    if (!std::isfinite(x))
        throw std::invalid_argument("Interpolation input must be finite");
    auto upper = std::upper_bound(axis.begin(), axis.end(), x);
    if (upper == axis.begin())
        return 0;
    return std::min(static_cast<std::size_t>(upper - axis.begin() - 1), axis.size() - 2);
}
double blend(double x, double a, double b, double fa, double fb) {
    const double result = fa + (x - a) / (b - a) * (fb - fa);
    if (!std::isfinite(fa) || !std::isfinite(fb) || !std::isfinite(result))
        throw std::invalid_argument("Nonfinite interpolation result");
    return result;
}
} // namespace
double LinearInterpolator::interpolate(double x, const std::vector<double> &axis,
                                       const std::vector<double> &values) const {
    validate_axis(axis);
    if (values.size() != axis.size())
        throw std::invalid_argument("1D table shape does not match its axis");
    const auto i = interval(x, axis);
    return blend(x, axis[i], axis[i + 1], values[i], values[i + 1]);
}
double BilinearInterpolator::interpolate(double row, double column, const std::vector<double> &rows,
                                         const std::vector<double> &columns,
                                         const std::vector<std::vector<double>> &values) const {
    validate_axis(rows);
    validate_axis(columns);
    if (values.size() != rows.size())
        throw std::invalid_argument("2D row count does not match its axis");
    for (const auto &values_row : values)
        if (values_row.size() != columns.size())
            throw std::invalid_argument("2D column count does not match its axis");
    const auto i = interval(row, rows), j = interval(column, columns);
    const double a = blend(column, columns[j], columns[j + 1], values[i][j], values[i][j + 1]);
    const double b =
        blend(column, columns[j], columns[j + 1], values[i + 1][j], values[i + 1][j + 1]);
    return blend(row, rows[i], rows[i + 1], a, b);
}
} // namespace dsd::pressureloss
