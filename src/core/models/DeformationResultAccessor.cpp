#include "DeformationResultAccessor.h"

#include <algorithm>
#include <cmath>

namespace fosd::core {
namespace {
bool finiteVec3(const std::array<double, 3> &v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
} // namespace

bool DeformationResultAccessor::hasFullDisplacements(const CalculationResult &result,
                                                     size_t expectedVertices) {
    if (result.flatDisplacementsMm.empty() || result.flatDisplacementsMm.size() % 3 != 0)
        return false;
    const size_t count = result.flatDisplacementsMm.size() / 3;
    return expectedVertices == 0 || count == expectedVertices;
}

bool DeformationResultAccessor::displacementByIndex(const CalculationResult &result,
                                                    uint32_t vertexIndex,
                                                    std::array<double, 3> &outMm) {
    if (!result.flatDisplacementsMm.empty()) {
        if (result.flatDisplacementsMm.size() % 3 != 0)
            return false;
        const size_t base = size_t(vertexIndex) * 3;
        if (base + 2 < result.flatDisplacementsMm.size()) {
            const std::array<double, 3> val{{result.flatDisplacementsMm[base],
                                             result.flatDisplacementsMm[base + 1],
                                             result.flatDisplacementsMm[base + 2]}};
            if (!finiteVec3(val))
                return false;
            outMm = val;
            return true;
        }
        return false;
    }
    if (result.gpuDeferredPoints && result.compiledModel && !result.nodeDofs.isEmpty()) {
        return result.compiledModel->evaluatePointMm(
                   vertexIndex, result.nodeDofs.constData(), size_t(result.nodeDofs.size()),
                   outMm) &&
               finiteVec3(outMm);
    }
    return false;
}

bool DeformationResultAccessor::displacementById(const CalculationResult &result, PointId id,
                                                 std::array<double, 3> &outMm,
                                                 const MeshGeometry *fallbackGeometry) {
    if (!result.flatDisplacementsMm.empty()) {
        const MeshGeometry *geometry =
            result.meshGeometry ? result.meshGeometry.get() : fallbackGeometry;
        uint32_t index = 0;
        if (geometry)
            return geometry->indexOf(id, index) ? displacementByIndex(result, index, outMm) : false;
        if (result.compiledModel) {
            if (result.compiledModel->contiguousPointIds) {
                if (id >= 0 && uint64_t(id) < uint64_t(result.compiledModel->vertexCount))
                    return displacementByIndex(result, uint32_t(id), outMm);
                return false;
            }
            const auto &ids = result.compiledModel->pointIds;
            const auto it = result.compiledModel->sortedPointIds
                                ? std::lower_bound(ids.begin(), ids.end(), id)
                                : std::find(ids.begin(), ids.end(), id);
            if (it != ids.end() && *it == id)
                return displacementByIndex(result, uint32_t(it - ids.begin()), outMm);
            return false;
        }
        return false;
    }
    if (result.gpuDeferredPoints && result.compiledModel && !result.nodeDofs.isEmpty()) {
        const MeshGeometry *geometry =
            result.meshGeometry ? result.meshGeometry.get() : fallbackGeometry;
        if (geometry) {
            uint32_t index = 0;
            return geometry->indexOf(id, index) &&
                   result.compiledModel->evaluatePointMm(
                       index, result.nodeDofs.constData(), size_t(result.nodeDofs.size()),
                       outMm) &&
                   finiteVec3(outMm);
        }
        return result.compiledModel->evaluatePointByIdMm(
                   id, result.nodeDofs.constData(), size_t(result.nodeDofs.size()), outMm) &&
               finiteVec3(outMm);
    }
    return false;
}

bool DeformationResultAccessor::deformedPositionById(const CalculationResult &result, PointId id,
                                                       double displayScale,
                                                       std::array<double, 3> &outMm,
                                                       const MeshGeometry *fallbackGeometry) {
    if (!std::isfinite(displayScale))
        return false;
    const MeshGeometry *geometry =
        result.meshGeometry ? result.meshGeometry.get() : fallbackGeometry;
    if (!geometry)
        return false;
    std::array<double, 3> orig{};
    if (!geometry->positionById(id, orig))
        return false;
    std::array<double, 3> disp{};
    if (!displacementById(result, id, disp, geometry))
        return false;
    const std::array<double, 3> pos{{orig[0] + displayScale * disp[0],
                                     orig[1] + displayScale * disp[1],
                                     orig[2] + displayScale * disp[2]}};
    if (!finiteVec3(pos))
        return false;
    outMm = pos;
    return true;
}

bool DeformationResultAccessor::externalDisplacementById(const CalculationResult &result,
                                                         PointId id,
                                                         std::array<double, 3> &outMm) {
    const auto it = result.externalDisplacementsMm.constFind(id);
    if (it == result.externalDisplacementsMm.constEnd() || !finiteVec3(it.value()))
        return false;
    outMm = it.value();
    return true;
}

bool DeformationResultAccessor::externalDeformedPositionById(
    const CalculationResult &result, PointId id, const std::array<double, 3> &originalMm,
    double displayScale, std::array<double, 3> &outMm) {
    if (!std::isfinite(displayScale) || !finiteVec3(originalMm))
        return false;
    std::array<double, 3> disp{};
    if (!externalDisplacementById(result, id, disp))
        return false;
    const std::array<double, 3> pos{{originalMm[0] + displayScale * disp[0],
                                     originalMm[1] + displayScale * disp[1],
                                     originalMm[2] + displayScale * disp[2]}};
    if (!finiteVec3(pos))
        return false;
    outMm = pos;
    return true;
}

} // namespace fosd::core
