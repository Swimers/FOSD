#pragma once

#include "config/CoreParameters.h"
#include <array>

namespace fosd {
namespace Calculation {

class ImuBSplineSurface final {
public:
    using ControlHeights = std::array<double, 12>;

    static bool containsXY(double xMm, double yMm);
    // Fit one complete 4x2 IMU frame and anchor the lower-left corner at Z = 0.
    static bool fit(const core::ImuFrame &frame, ControlHeights &heightsMm,
                    const ImuMountingOrder &order = {});
    static double heightMm(double xMm, double yMm, const ControlHeights &heightsMm);
};

} // namespace Calculation
} // namespace fosd
