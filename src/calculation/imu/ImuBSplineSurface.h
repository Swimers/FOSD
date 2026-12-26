#pragma once

#include "config/interfaces/CoreParameters.h"
#include <array>

namespace fosd {
namespace Calculation {

class ImuBSplineSurface final {
public:
    using ControlHeights = std::array<double, 12>;

    static bool containsXY(double xMm, double yMm);
    // Fit one complete 4x2 IMU frame using Yamaura et al. (2015) uniform
    // bi-quadratic B-spline (12 control heights, body-to-world absolute normal)
    // and anchor h(0, 0) = 0 at the lower-left domain corner.
    static bool fit(const core::ImuFrame &frame, ControlHeights &heightsMm,
                    const ImuMountingOrder &order = {}, double lambda = 0.0);
    static double heightMm(double xMm, double yMm, const ControlHeights &heightsMm);
};

} // namespace Calculation
} // namespace fosd
