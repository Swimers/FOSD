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
        return id >= 0 && id < vertexCount && evaluatePointMm(uint32_t(id), dofs, count, outMm);
    const auto it = std::lower_bound(pointIds.begin(), pointIds.end(), id);
    return it != pointIds.end() && *it == id &&
           evaluatePointMm(uint32_t(it - pointIds.begin()), dofs, count, outMm);
}

bool CompiledDeformationModel::evaluateAllMm(const double *dofs, size_t count,
                                             std::vector<double> &outFlatMm, bool useParallel) const {
    if (spans.size() != vertexCount || constOffset.size() != vertexCount ||
        !validDofs(dofs, count, dofCount) || vertexCount > outFlatMm.max_size() / 3)
        return false;
    outFlatMm.resize(size_t(vertexCount) * 3);
    double *out = outFlatMm.data();
    std::atomic<bool> ok{true};
    auto evaluateRange = [&](uint32_t begin, uint32_t end) {
        for (uint32_t i = begin; i < end; ++i) {
            if (!evaluateRow(i, dofs, out + size_t(i) * 3)) {
                ok.store(false, std::memory_order_relaxed);
                return;
            }
        }
    };

    // Bound thread launch cost for small meshes and keep one chunk on the caller.
    constexpr uint32_t minChunk = 8192;
    const uint32_t workers = useParallel && vertexCount >= 2 * minChunk
        ? std::min({vertexCount / minChunk, std::max(1u, std::thread::hardware_concurrency()), 8u})
        : 1;
    std::vector<std::thread> threads;
    threads.reserve(workers - 1);
    const uint32_t chunk = vertexCount / workers;
    uint32_t begin = 0;
    for (uint32_t i = 1; i < workers; ++i) {
        try {
            threads.emplace_back(evaluateRange, begin, begin + chunk);
        } catch (const std::system_error &) {
            break; // Thread creation failed. Finish all unassigned rows here.
        }
        begin += chunk;
    }
    evaluateRange(begin, vertexCount);
    for (auto &thread : threads)
        thread.join();
    if (!ok.load(std::memory_order_relaxed)) {
        outFlatMm.clear();
        return false;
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
