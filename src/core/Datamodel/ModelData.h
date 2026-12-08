#pragma once

#include "FrameData.h"
#include <QMap>

namespace fosd {
namespace core {
using PointId = qint64;

using PointMap = QMap<PointId, QVector<double>>;
using ModelData = PointMap;
using ModelDataPtr = std::shared_ptr<const ModelData>;

enum class GeometrySource { Displacement, SurfacePositions };

struct CalculationResult {
    FrameSnapshotPtr sourceFrame;
    QString algorithmId;
    quint64 revision = 0;
    quint64 modelRevision = 0;
    quint64 configurationRevision = 0;
    QVector<double> strains;
    // Opaque algorithm intermediate data, retained for diagnostics only.
    // The orchestration layer does not interpret its layout or validate it.
    QVector<double> nodeDofs;
    PointMap displacementMap; // {dx,dy,dz}, millimetres. Empty for direct surfaces.
    ModelData deformedModel;  // Final vertex coordinates in millimetres, before display scaling.
    PointMap externalDisplacementMap; // {dx,dy,dz} in mm for external displayed points inside domain.
    ModelData externalDeformedModel;  // Final coordinates in mm for external displayed points.
    GeometrySource geometrySource = GeometrySource::Displacement;
};
using CalculationResultPtr = std::shared_ptr<const CalculationResult>;

} // namespace core
} // namespace fosd

Q_DECLARE_METATYPE(fosd::core::PointMap)
Q_DECLARE_METATYPE(fosd::core::CalculationResultPtr)
