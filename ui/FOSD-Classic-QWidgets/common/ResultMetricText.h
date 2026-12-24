#pragma once

#include "core/Datamodel/ModelData.h"
#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace fosd {
namespace ui {
namespace classic {

inline QString resultMetricText(const core::CalculationResult &result, int precision = 8) {
    if (result.geometrySource == core::GeometrySource::SurfacePositions) {
        if (result.deformedModel.isEmpty())
            return QStringLiteral("--");
        const auto heights = std::minmax_element(
            result.deformedModel.cbegin(), result.deformedModel.cend(),
            [](const QVector<double> &a, const QVector<double> &b) { return a[2] < b[2]; });
        return QCoreApplication::translate("ResultMetricText", "%1 至 %2 mm")
            .arg(QString::number((*heights.first)[2], 'g', precision),
                 QString::number((*heights.second)[2], 'g', precision));
    }
    if (result.displacementMap.isEmpty())
        return QStringLiteral("--");
    double maximumSquared = 0.0;
    for (const auto &d : result.displacementMap)
        if (d.size() == 3)
            maximumSquared = qMax(maximumSquared, d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    return QString::number(std::sqrt(maximumSquared), 'g', precision) + QStringLiteral(" mm");
}

} // namespace classic
} // namespace ui
} // namespace fosd
