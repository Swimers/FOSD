#pragma once

#include "calculation/interfaces/IFrameIFE.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace fosd::Calculation::detail {

// A row callback supplies sparse coefficients and an optional affine offset in mm.
// Never publish a partial table, even if only the last point is outside the domain.
template <class RowFunction>
core::CompiledDeformationModelPtr compileWeights(
    const core::MeshGeometry &model, const QString &algorithmId, quint64 modelRevision,
    quint64 configurationRevision, uint32_t dofCount, uint32_t entriesPerRow,
    RowFunction row) {
    constexpr auto maxIndex = std::numeric_limits<uint32_t>::max();
    if (!model.isValid() || model.isEmpty())
        return nullptr;
    static std::atomic<uint64_t> s_nextModelUid{1};
    auto table = std::make_shared<core::CompiledDeformationModel>();
    table->algorithmId = algorithmId;
    table->modelUid = s_nextModelUid.fetch_add(1, std::memory_order_relaxed);
    table->modelRevision = modelRevision;
    table->configurationRevision = configurationRevision;
    table->dofCount = dofCount;
    table->vertexCount = uint32_t(model.vertexCount());
    table->pointIds.reserve(table->vertexCount);
    table->spans.reserve(table->vertexCount);
    table->constOffset.reserve(table->vertexCount);
    table->entries.reserve(size_t(table->vertexCount) * entriesPerRow);

    const auto finite = [](double x, double y, double z) {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    };
    bool valid = true;
    auto add = [&](uint32_t index, double x, double y, double z) {
        if (index >= dofCount || !finite(x, y, z))
            valid = false;
        else if (x != 0 || y != 0 || z != 0)
            table->entries.push_back({index, x, y, z});
    };
    for (qsizetype i = 0; i < model.pointIds.size(); ++i) {
        const auto id = model.pointIds[i];
        const auto &p = model.positionsMm[i];
        uint32_t index = 0;
        // Each ID must resolve back to this row, including for reordered meshes.
        if (!model.indexOf(id, index) || index != uint32_t(i) || !finite(p[0], p[1], p[2]))
            return nullptr;
        const auto start = uint32_t(table->entries.size());
        Displacement offset{};
        if (!row(Point3D{p[0], p[1], p[2]}, add, offset) || !valid ||
            !finite(offset[0], offset[1], offset[2]) || table->entries.size() > maxIndex)
            return nullptr;
        table->contiguousPointIds &= id == core::PointId(i);
        table->sortedPointIds &= i == 0 || model.pointIds[i - 1] < id;
        table->pointIds.push_back(id);
        const uint32_t rowCount = uint32_t(table->entries.size()) - start;
        table->spans.push_back({start, rowCount});
        table->constOffset.push_back(offset);
        double rowL1 = 0.0;
        for (uint32_t k = 0; k < rowCount; ++k) {
            const auto &e = table->entries[size_t(start) + k];
            rowL1 += std::max({std::abs(e.wx), std::abs(e.wy), std::abs(e.wz)});
        }
        if (!std::isfinite(rowL1))
            return nullptr;
        table->maxRowWeightL1 = std::max(table->maxRowWeightL1, rowL1);
        table->maxConstOffset = std::max(
            table->maxConstOffset,
            std::max({std::abs(offset[0]), std::abs(offset[1]), std::abs(offset[2])}));
    }
    return table;
}

// Two equal beam elements, with translation in metres and small rotations in radians.
inline core::CompiledDeformationModelPtr compileBeamWeights(
    const core::MeshGeometry &model, const QString &algorithmId, quint64 modelRevision,
    quint64 configurationRevision, uint32_t dofCount, double lengthMm, double neutralZMm) {
    return compileWeights(model, algorithmId, modelRevision, configurationRevision, dofCount, 14,
        [&](const Point3D &p, auto add, Displacement &) {
            if (p.x < 0 || p.x > lengthMm)
                return true;
            const double length = (lengthMm / 1000.) * .5;
            const double x = p.x / 1000.;
            const double z = p.z - neutralZMm;
            const bool first = x <= length;
            const uint32_t left = first ? 0 : 8;
            const double t = 2 * (x - (first ? 0 : length)) / length - 1;
            const double q = 1 - t * t;
            const double cubic = length / 24 * q * 1000.;
            auto rotations = [&](uint32_t base, double quadratic, double bending) {
                // HYY has only 20 rows. The two absent tip rotations are zero.
                if (base + 1 < dofCount) {
                    add(base, z * quadratic, 0, bending);
                    add(base + 1, -p.y * quadratic, -bending, 0);
                }
            };
            auto end = [&](uint32_t base, double linear, double quadratic, double bending) {
                add(base, 1000 * linear, 0, 0);
                add(base + 1, 0, 1000 * linear, 0);
                add(base + 2, 0, 0, 1000 * linear);
                add(base + 3, 0, -z * linear, p.y * linear);
                rotations(base + 4, quadratic, bending);
            };
            end(left, .5 * (1 - t), .5 * t * (t - 1), cubic * (2 * t - 3));
            rotations(left + 6, q, cubic * (-4 * t));
            end(left + 8, .5 * (1 + t), .5 * t * (t + 1), cubic * (2 * t + 3));
            return true;
        });
}

} // namespace fosd::Calculation::detail
