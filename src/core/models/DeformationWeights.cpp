#include "DeformationWeights.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <system_error>
#include <thread>

namespace fosd::core {
namespace {
bool validDofs(const double *dofs, size_t count, uint32_t expected) {
    return dofs && count == expected &&
           std::all_of(dofs, dofs + count, [](double x) { return std::isfinite(x); });
}
} // namespace

bool detail::DisplacementExtrema::add(const double *mm) {
    if (!mm || !std::isfinite(mm[0]) || !std::isfinite(mm[1]) || !std::isfinite(mm[2]))
        return false;
    // Use scaled arithmetic when squaring could overflow or lose tiny displacements.
    const double peak = std::max({std::abs(mm[0]), std::abs(mm[1]), std::abs(mm[2])});
    const double magnitude = peak > 7e153 || (peak > 0 && peak < 1e-153)
        ? std::hypot(mm[0], mm[1], mm[2])
        : std::sqrt(mm[0] * mm[0] + mm[1] * mm[1] + mm[2] * mm[2]);
    if (!std::isfinite(magnitude))
        return false;
    if (!values.valid) {
        values.minMm = values.maxMm = {mm[0], mm[1], mm[2]};
        values.minMagnitudeMm = values.maxMagnitudeMm = magnitude;
        values.valid = true;
        return true;
    }
    for (size_t axis = 0; axis < 3; ++axis) {
        values.minMm[axis] = std::min(values.minMm[axis], mm[axis]);
        values.maxMm[axis] = std::max(values.maxMm[axis], mm[axis]);
    }
    values.minMagnitudeMm = std::min(values.minMagnitudeMm, magnitude);
    values.maxMagnitudeMm = std::max(values.maxMagnitudeMm, magnitude);
    return true;
}

void detail::DisplacementExtrema::merge(const DisplacementExtrema &other) {
    const auto &rhs = other.values;
    if (!rhs.valid)
        return;
    if (!values.valid) {
        values = rhs;
        return;
    }
    for (size_t axis = 0; axis < 3; ++axis) {
        values.minMm[axis] = std::min(values.minMm[axis], rhs.minMm[axis]);
        values.maxMm[axis] = std::max(values.maxMm[axis], rhs.maxMm[axis]);
    }
    values.minMagnitudeMm = std::min(values.minMagnitudeMm, rhs.minMagnitudeMm);
    values.maxMagnitudeMm = std::max(values.maxMagnitudeMm, rhs.maxMagnitudeMm);
}

bool detail::DisplacementExtrema::finish(DeformationStatistics &out, quint64 modelRevision,
                                         quint64 configurationRevision) const {
    out = values;
    if (!out.valid)
        return false;
    out.modelRevision = modelRevision;
    out.configurationRevision = configurationRevision;
    for (size_t axis = 0; axis < 3; ++axis)
        out.maxAbsMm[axis] = std::max(std::abs(out.minMm[axis]), std::abs(out.maxMm[axis]));
    return true;
}

bool CompiledDeformationModel::evaluateRow(uint32_t index, const double *dofs, double *out) const {
    const auto span = spans[index];
    if (span.offset > entries.size() || span.count > entries.size() - span.offset)
        return false;
    auto [x, y, z] = constOffset[index];
    for (size_t i = span.offset, end = i + span.count; i < end; ++i) {
        const auto &w = entries[i];
        if (w.dofIndex >= dofCount)
            return false;
        const double d = dofs[w.dofIndex];
        x += w.wx * d;
        y += w.wy * d;
        z += w.wz * d;
    }
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
        return false;
    out[0] = x;
    out[1] = y;
    out[2] = z;
    return true;
}

bool CompiledDeformationModel::evaluatePointMm(uint32_t index, const double *dofs, size_t count,
                                               std::array<double, 3> &outMm) const {
    return index < vertexCount && index < spans.size() && index < constOffset.size() &&
           validDofs(dofs, count, dofCount) && evaluateRow(index, dofs, outMm.data());
}

bool CompiledDeformationModel::evaluatePointByIdMm(PointId id, const double *dofs, size_t count,
                                                   std::array<double, 3> &outMm) const {
    if (contiguousPointIds)
        return id >= 0 && uint64_t(id) < vertexCount &&
               evaluatePointMm(uint32_t(id), dofs, count, outMm);
    const auto it = sortedPointIds ? std::lower_bound(pointIds.begin(), pointIds.end(), id)
                                   : std::find(pointIds.begin(), pointIds.end(), id);
    return it != pointIds.end() && *it == id &&
           evaluatePointMm(uint32_t(it - pointIds.begin()), dofs, count, outMm);
}

bool CompiledDeformationModel::evaluateAllMm(const double *dofs, size_t count,
                                             std::vector<double> &outFlatMm, bool useParallel,
                                             DeformationStatistics *outStats) const {
    return evaluateRowsMm(dofs, count, &outFlatMm, useParallel, outStats);
}

bool CompiledDeformationModel::reduceStatisticsMm(const double *dofs, size_t count,
                                                  DeformationStatistics &outStats,
                                                  bool useParallel) const {
    return evaluateRowsMm(dofs, count, nullptr, useParallel, &outStats);
}

bool CompiledDeformationModel::evaluateRowsMm(const double *dofs, size_t count,
                                              std::vector<double> *outFlatMm, bool useParallel,
                                              DeformationStatistics *outStats) const {
    if (outStats)
        *outStats = {};
    if (!vertexCount || spans.size() != vertexCount || constOffset.size() != vertexCount ||
        !validDofs(dofs, count, dofCount) ||
        (outFlatMm && vertexCount > outFlatMm->max_size() / 3)) {
        if (outFlatMm)
            outFlatMm->clear();
        return false;
    }
    if (outFlatMm)
        outFlatMm->resize(size_t(vertexCount) * 3);
    double *out = outFlatMm ? outFlatMm->data() : nullptr;
    constexpr uint32_t maxWorkers = 8;
    std::array<detail::DisplacementExtrema, maxWorkers> partial;
    std::atomic<bool> ok{true};
    auto evaluateRange = [&](uint32_t worker, uint32_t begin, uint32_t end) {
        detail::DisplacementExtrema extrema;
        double scratch[3];
        for (uint32_t i = begin; i < end; ++i) {
            double *mm = out ? out + size_t(i) * 3 : scratch;
            if (!evaluateRow(i, dofs, mm) || (outStats && !extrema.add(mm))) {
                ok.store(false, std::memory_order_relaxed);
                return;
            }
        }
        if (outStats)
            partial[worker] = extrema;
    };

    // Bound thread launch cost for small meshes and keep one chunk on the caller.
    constexpr uint32_t minChunk = 8192;
    const uint32_t workers = useParallel && vertexCount >= 2 * minChunk
        ? std::min({vertexCount / minChunk, std::max(1u, std::thread::hardware_concurrency()), maxWorkers})
        : 1;
    std::vector<std::thread> threads;
    threads.reserve(workers - 1);
    const uint32_t chunk = vertexCount / workers;
    uint32_t begin = 0;
    for (uint32_t i = 1; i < workers; ++i) {
        try {
            threads.emplace_back(evaluateRange, i, begin, begin + chunk);
        } catch (const std::system_error &) {
            break; // Thread creation failed. Finish all unassigned rows here.
        }
        begin += chunk;
    }
    evaluateRange(0, begin, vertexCount);
    for (auto &thread : threads)
        thread.join();
    if (!ok.load(std::memory_order_relaxed)) {
        if (outFlatMm)
            outFlatMm->clear();
        return false;
    }
    if (outStats) {
        for (size_t i = 1; i <= threads.size(); ++i)
            partial[0].merge(partial[i]);
        return partial[0].finish(*outStats, modelRevision, configurationRevision);
    }
    return true;
}

std::vector<GpuWeightEntry> CompiledDeformationModel::packGpuWeights() const {
    std::vector<GpuWeightEntry> packed;
    packed.reserve(entries.size());
    for (const auto &w : entries)
        packed.push_back({float(w.dofIndex), float(w.wx), float(w.wy), float(w.wz)});
    return packed;
}

std::vector<float> CompiledDeformationModel::packGpuConstOffsets() const {
    std::vector<float> packed;
    packed.reserve(constOffset.size() * 3);
    for (const auto &row : constOffset)
        for (double value : row)
            packed.push_back(float(value));
    return packed;
}

double CompiledDeformationModel::estimateMaxDisplacementBoundMm(const double *dofs,
                                                                size_t count) const {
    if (!dofs || count == 0)
        return 0.0;
    double maxAbsDof = 0.0;
    for (size_t i = 0; i < count; ++i) {
        if (std::isfinite(dofs[i]))
            maxAbsDof = std::max(maxAbsDof, std::abs(dofs[i]));
    }
    double l1 = maxRowWeightL1;
    double cMax = maxConstOffset;
    if (l1 == 0.0 && !entries.empty() && !spans.empty()) {
        // Handle manually constructed models in tests that did not go through compileWeights().
        for (const auto &s : spans) {
            double rowL1 = 0.0;
            for (size_t k = s.offset, end = std::min(entries.size(), size_t(s.offset) + s.count);
                 k < end; ++k) {
                const auto &e = entries[k];
                rowL1 += std::max({std::abs(e.wx), std::abs(e.wy), std::abs(e.wz)});
            }
            l1 = std::max(l1, rowL1);
        }
        for (const auto &o : constOffset)
            cMax = std::max(cMax, std::max({std::abs(o[0]), std::abs(o[1]), std::abs(o[2])}));
    }
    return cMax + l1 * maxAbsDof;
}

} // namespace fosd::core
