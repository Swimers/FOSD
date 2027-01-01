#pragma once

#include "CalculationResult.h"
#include "MeshGeometry.h"
#include <array>
#include <cstdint>

namespace fosd::core {

// Unified read-only accessor separating single-point queries from full-mesh access.
// Prefers contiguous flatDisplacementsMm, evaluates deferred GPU frames on demand
// in double precision, and rejects missing/invalid/nonfinite values cleanly.
class DeformationResultAccessor final {
public:
    static bool hasFullDisplacements(const CalculationResult &result, size_t expectedVertices = 0);
    static bool displacementByIndex(const CalculationResult &result, uint32_t vertexIndex,
                                    std::array<double, 3> &outMm);
    static bool displacementById(const CalculationResult &result, PointId id,
                                 std::array<double, 3> &outMm,
                                 const MeshGeometry *fallbackGeometry = nullptr);
    static bool deformedPositionById(const CalculationResult &result, PointId id,
                                     double displayScale, std::array<double, 3> &outMm,
                                     const MeshGeometry *fallbackGeometry = nullptr);
    static bool externalDisplacementById(const CalculationResult &result, PointId id,
                                         std::array<double, 3> &outMm);
    static bool externalDeformedPositionById(const CalculationResult &result, PointId id,
                                             const std::array<double, 3> &originalMm,
                                             double displayScale, std::array<double, 3> &outMm);
};

} // namespace fosd::core
