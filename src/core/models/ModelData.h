#pragma once

#include "FrameData.h"
#include "DeformationWeights.h"
#include <QMap>

namespace fosd {
namespace core {
using PointMap = QMap<PointId, QVector<double>>;
using ModelData = PointMap;
using ModelDataPtr = std::shared_ptr<const ModelData>;

struct CalculationResult {
    FrameSnapshotPtr sourceFrame;
    QString algorithmId;
    quint64 revision = 0;
    quint64 modelRevision = 0;
    quint64 configurationRevision = 0;
    QVector<double> strains;
    // Algorithm-specific DOFs, also used by compiledModel for deferred evaluation.
    QVector<double> nodeDofs;
    PointMap displacementMap; // {dx,dy,dz}, millimetres. Empty for direct surfaces.
    ModelData deformedModel;  // Final vertex coordinates in millimetres, before display scaling.
    PointMap externalDisplacementMap; // {dx,dy,dz} in mm for external displayed points inside domain.
    ModelData externalDeformedModel;  // Final coordinates in mm for external displayed points.
    GeometrySource geometrySource = GeometrySource::Displacement;
    CompiledDeformationModelPtr compiledModel;
    // Triples in compiled point order: displacements or absolute surface positions.
    std::vector<double> flatDisplacementsMm;
    // Full mesh maps may be empty. External points are always evaluated on CPU.
    bool gpuDeferredPoints = false;
};
using CalculationResultPtr = std::shared_ptr<const CalculationResult>;

} // namespace core
} // namespace fosd

Q_DECLARE_METATYPE(fosd::core::PointMap)
Q_DECLARE_METATYPE(fosd::core::CalculationResultPtr)
