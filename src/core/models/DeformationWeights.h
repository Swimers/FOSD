#pragma once

#include <QString>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace fosd::core {

using PointId = qint64;
enum class GeometrySource { Displacement, SurfacePositions };

struct GpuWeightEntry {
    float dofIndex, wx, wy, wz;
};
static_assert(sizeof(GpuWeightEntry) == 16, "One GL_RGBA32F texel per entry");

struct WeightEntry {
    uint32_t dofIndex;
    double wx, wy, wz;
};

struct VertexWeightSpan {
    uint32_t offset, count;
};

// Immutable after compilation. Each row evaluates offset + sum(weight * dof) in mm.
struct CompiledDeformationModel {
    QString algorithmId;
    quint64 modelRevision = 0;
    quint64 configurationRevision = 0;
    GeometrySource geometrySource = GeometrySource::Displacement;
    uint32_t dofCount = 0;
    uint32_t vertexCount = 0;
    bool contiguousPointIds = true;
    double maxRowWeightL1 = 0.0; // Conservative upper bound on sum_k max(|wx|,|wy|,|wz|) per vertex (mm / dof-unit).
    double maxConstOffset = 0.0; // Conservative upper bound on max(|cx|,|cy|,|cz|) across vertices (mm).
    std::vector<PointId> pointIds; // Sorted in ModelData order, including sparse IDs.
    std::vector<VertexWeightSpan> spans;
    std::vector<WeightEntry> entries;
    std::vector<std::array<double, 3>> constOffset;

    double estimateMaxDisplacementBoundMm(const double *dofs, size_t count) const;

    bool evaluatePointMm(uint32_t vertexIndex, const double *dofs, size_t count,
                         std::array<double, 3> &outMm) const;
    bool evaluatePointByIdMm(PointId pointId, const double *dofs, size_t count,
                             std::array<double, 3> &outMm) const;
    bool evaluateAllMm(const double *dofs, size_t count, std::vector<double> &outFlatMm,
                       bool useParallel = true) const;
    std::vector<GpuWeightEntry> packGpuWeights() const;
    std::vector<float> packGpuConstOffsets() const;

private:
    bool evaluateRow(uint32_t index, const double *dofs, double *out) const;
};

using CompiledDeformationModelPtr = std::shared_ptr<const CompiledDeformationModel>;

} // namespace fosd::core
