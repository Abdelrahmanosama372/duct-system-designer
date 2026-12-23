#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

// View coordinates, independent of drawing units and the viewport's world-space target.
namespace AnalysisLocateView {
struct Frame {
    double x, y, height;
};

inline Frame Fit(double left, double bottom, double right, double top, double aspect, double minimum_size) {
    if (!std::isfinite(aspect) || aspect <= 0 || !std::isfinite(minimum_size) || minimum_size <= 0 ||
        !std::isfinite(left) || !std::isfinite(bottom) || !std::isfinite(right) || !std::isfinite(top) ||
        right < left || top < bottom)
        throw std::invalid_argument("The element or viewport has invalid bounds");
    return {(left + right) * 0.5, (bottom + top) * 0.5,
            (std::max)({minimum_size, (top - bottom) * 2.0, (right - left) * 2.0 / aspect})};
}

struct Area {
    double left, top, right, bottom;

    double Width() const {
        return right - left;
    }

    double Height() const {
        return bottom - top;
    }
};

inline Area Unobscured(const Area &viewport, const Area &palette) {
    const Area overlap{(std::max)(viewport.left, palette.left), (std::max)(viewport.top, palette.top),
                       (std::min)(viewport.right, palette.right), (std::min)(viewport.bottom, palette.bottom)};
    if (overlap.Width() <= 0 || overlap.Height() <= 0)
        return viewport;
    const Area choices[] = {{viewport.left, viewport.top, overlap.left, viewport.bottom},
                            {overlap.right, viewport.top, viewport.right, viewport.bottom},
                            {viewport.left, viewport.top, viewport.right, overlap.top},
                            {viewport.left, overlap.bottom, viewport.right, viewport.bottom}};
    Area best = viewport;
    double largest = 0;
    for (const auto &area : choices)
        if (const double size = area.Width() * area.Height(); size > largest) {
            largest = size;
            best = area;
        }
    return best;
}

inline Frame FitVisible(double left, double bottom, double right, double top, double aspect, double minimum_size,
                        const Area &viewport, const Area &visible) {
    if (viewport.Width() <= 0 || viewport.Height() <= 0 || visible.Width() <= 0 || visible.Height() <= 0)
        throw std::invalid_argument("The visible drawing area is empty");
    const double fraction_x = visible.Width() / viewport.Width();
    const double fraction_y = visible.Height() / viewport.Height();
    auto result = Fit(left, bottom, right, top, aspect * fraction_x / fraction_y, minimum_size);
    result.height /= fraction_y;
    const double offset_x = ((visible.left + visible.right) * 0.5 - viewport.left) / viewport.Width() - 0.5;
    const double offset_y = ((visible.top + visible.bottom) * 0.5 - viewport.top) / viewport.Height() - 0.5;
    result.x -= offset_x * result.height * aspect;
    result.y += offset_y * result.height;
    return result;
}

inline Frame Interpolate(const Frame &start, const Frame &finish, double progress) {
    if (start.height <= 0 || finish.height <= 0)
        throw std::invalid_argument("The viewport has an invalid scale");
    const double t = std::clamp(progress, 0.0, 1.0);
    const double eased = t * t * (3.0 - 2.0 * t);
    return {start.x + (finish.x - start.x) * eased, start.y + (finish.y - start.y) * eased,
            std::exp(std::log(start.height) + (std::log(finish.height) - std::log(start.height)) * eased)};
}
} // namespace AnalysisLocateView
