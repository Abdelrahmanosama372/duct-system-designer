#pragma once
#include <vector>
namespace dsd::pressureloss {
class LinearInterpolator {
  public:
    double interpolate(double x, const std::vector<double> &axis,
                       const std::vector<double> &values) const;
};
class BilinearInterpolator {
  public:
    double interpolate(double row, double column, const std::vector<double> &rows,
                       const std::vector<double> &columns,
                       const std::vector<std::vector<double>> &values) const;
};
void validate_axis(const std::vector<double> &axis);
} // namespace dsd::pressureloss
