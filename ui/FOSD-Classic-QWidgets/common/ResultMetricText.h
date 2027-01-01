#pragma once

#include "core/models/CalculationResult.h"
#include <QString>
#include <algorithm>
#include <cmath>

namespace fosd::ui::classic {

inline QString resultMetricText(const core::CalculationResult &result, int precision = 8,
                                const core::DeformationStatisticsPtr &cachedStats = {}) {
    const auto matches = [&](const core::DeformationStatisticsPtr &stats) {
        return stats && stats->matchesResult(result.modelRevision, result.configurationRevision,
                                              result.revision);
    };
    const auto &stats = matches(result.statistics) ? result.statistics : cachedStats;
    double maximum = 0.0;
    if (matches(stats)) {
        maximum = stats->maxMagnitudeMm;
        if (!std::isfinite(maximum))
            return QStringLiteral("--");
    } else {
        const auto &flat = result.flatDisplacementsMm;
        if (flat.empty() || flat.size() % 3 != 0)
            return QStringLiteral("--");
        for (size_t i = 0; i < flat.size(); i += 3) {
            if (!std::isfinite(flat[i]) || !std::isfinite(flat[i + 1]) || !std::isfinite(flat[i + 2]))
                return QStringLiteral("--");
            const double magnitude = std::hypot(flat[i], flat[i + 1], flat[i + 2]);
            if (!std::isfinite(magnitude))
                return QStringLiteral("--");
            maximum = std::max(maximum, magnitude);
        }
    }
    return QString::number(maximum, 'g', precision) + QStringLiteral(" mm");
}

} // namespace fosd::ui::classic
