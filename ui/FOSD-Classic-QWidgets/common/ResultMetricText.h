#pragma once

#include "core/models/DeformationWeights.h"
#include "core/models/ModelData.h"
#include <QCoreApplication>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace fosd {
namespace ui {
namespace classic {

inline QString resultMetricText(const core::CalculationResult &result, int precision = 8) {
    if (result.geometrySource == core::GeometrySource::SurfacePositions) {
        if (result.deformedModel.isEmpty()) {
            if (result.gpuDeferredPoints && result.compiledModel && !result.nodeDofs.isEmpty()) {
                std::vector<double> flat;
                const std::vector<double> dofs(result.nodeDofs.cbegin(), result.nodeDofs.cend());
                if (result.compiledModel->evaluateAllMm(dofs.data(), dofs.size(), flat) &&
                    flat.size() >= 3) {
                    double minZ = std::numeric_limits<double>::infinity();
                    double maxZ = -std::numeric_limits<double>::infinity();
                    for (size_t i = 2; i < flat.size(); i += 3) {
                        minZ = std::min(minZ, flat[i]);
                        maxZ = std::max(maxZ, flat[i]);
                    }
                    if (std::isfinite(minZ) && std::isfinite(maxZ)) {
                        return QCoreApplication::translate("ResultMetricText", "%1 至 %2 mm")
                            .arg(QString::number(minZ, 'g', precision),
                                 QString::number(maxZ, 'g', precision));
                    }
                }
            }
            return QStringLiteral("--");
        }
        const auto heights = std::minmax_element(
            result.deformedModel.cbegin(), result.deformedModel.cend(),
            [](const QVector<double> &a, const QVector<double> &b) { return a[2] < b[2]; });
        return QCoreApplication::translate("ResultMetricText", "%1 至 %2 mm")
            .arg(QString::number((*heights.first)[2], 'g', precision),
                 QString::number((*heights.second)[2], 'g', precision));
    }
    if (result.displacementMap.isEmpty()) {
        if (result.gpuDeferredPoints && result.compiledModel && !result.nodeDofs.isEmpty()) {
            std::vector<double> flat;
            const std::vector<double> dofs(result.nodeDofs.cbegin(), result.nodeDofs.cend());
            if (result.compiledModel->evaluateAllMm(dofs.data(), dofs.size(), flat) &&
                !flat.empty()) {
                double maximumSquared = 0.0;
                for (size_t i = 0; i + 2 < flat.size(); i += 3) {
                    const double sq = flat[i] * flat[i] + flat[i + 1] * flat[i + 1] +
                                      flat[i + 2] * flat[i + 2];
                    if (sq > maximumSquared)
                        maximumSquared = sq;
                }
                return QString::number(std::sqrt(maximumSquared), 'g', precision) +
                       QStringLiteral(" mm");
            }
        }
        return QStringLiteral("--");
    }
    double maximumSquared = 0.0;
    for (const auto &d : result.displacementMap)
        if (d.size() == 3)
            maximumSquared = qMax(maximumSquared, d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    return QString::number(std::sqrt(maximumSquared), 'g', precision) + QStringLiteral(" mm");
}

} // namespace classic
} // namespace ui
} // namespace fosd
