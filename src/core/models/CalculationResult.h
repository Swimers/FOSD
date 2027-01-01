#pragma once

#include "DeformationStatistics.h"
#include "DeformationWeights.h"
#include "FrameData.h"
#include "MeshGeometry.h"

namespace fosd {
namespace core {

struct CalculationResult {
    FrameSnapshotPtr sourceFrame;
    QString algorithmId;
    quint64 revision = 0;
    quint64 modelRevision = 0;
    quint64 configurationRevision = 0;
    QVector<double> strains;
    // Algorithm-specific DOFs, also used by compiledModel for deferred evaluation.
    QVector<double> nodeDofs;
    MeshGeometryPtr meshGeometry;
    CompiledDeformationModelPtr compiledModel;
    // Triples in meshGeometry / compiledModel vertex order: displacements in mm.
    std::vector<double> flatDisplacementsMm;
    // Full mesh displacement arrays are empty on deferred GPU frames.
    bool gpuDeferredPoints = false;
    ExternalPointMap externalDisplacementsMm;
    DeformationStatisticsPtr statistics;
};
using CalculationResultPtr = std::shared_ptr<const CalculationResult>;

} // namespace core
} // namespace fosd

Q_DECLARE_METATYPE(fosd::core::CalculationResultPtr)
