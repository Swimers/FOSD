#include "MeshGeometry.h"

#include <cmath>
#include <limits>

namespace fosd::core {

bool MeshGeometry::isValid() const {
    if (pointIds.size() < 0 || positionsMm.size() != pointIds.size())
        return false;
    const size_t n = size_t(pointIds.size());
    if (n > size_t(std::numeric_limits<uint32_t>::max()))
        return false;
    if (!contiguousZeroBased && idToIndex.size() != n)
        return false;
    return true;
}

bool MeshGeometry::indexOf(PointId id, uint32_t &outIndex) const {
    if (id < 0 || pointIds.isEmpty())
        return false;
    if (contiguousZeroBased) {
        if (uint64_t(id) >= uint64_t(pointIds.size()))
            return false;
        outIndex = static_cast<uint32_t>(id);
        return true;
    }
    const auto it = idToIndex.find(id);
    if (it == idToIndex.end())
        return false;
    outIndex = it->second;
    return true;
}

bool MeshGeometry::positionByIndex(uint32_t index, std::array<double, 3> &outMm) const {
    if (pointIds.size() < 0 || uint64_t(index) >= uint64_t(pointIds.size()) ||
        positionsMm.size() != pointIds.size())
        return false;
    outMm = positionsMm[qsizetype(index)];
    return true;
}

bool MeshGeometry::positionById(PointId id, std::array<double, 3> &outMm) const {
    uint32_t index = 0;
    return indexOf(id, index) && positionByIndex(index, outMm);
}

bool MeshGeometry::finalizeInPlace() {
    if (pointIds.size() < 0 || positionsMm.size() != pointIds.size() ||
        size_t(pointIds.size()) > size_t(std::numeric_limits<uint32_t>::max())) {
        idToIndex.clear();
        contiguousZeroBased = false;
        return false;
    }
    const qsizetype n = pointIds.size();
    for (qsizetype i = 0; i < n; ++i) {
        const auto &p = positionsMm[i];
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
            idToIndex.clear();
            contiguousZeroBased = false;
            return false;
        }
    }
    bool contiguous = true;
    for (qsizetype i = 0; i < n; ++i) {
        if (pointIds[i] < 0) {
            idToIndex.clear();
            contiguousZeroBased = false;
            return false;
        }
        if (pointIds[i] != PointId(i))
            contiguous = false;
    }
    contiguousZeroBased = contiguous;
    idToIndex.clear();
    if (!contiguous) {
        idToIndex.reserve(size_t(n));
        for (qsizetype i = 0; i < n; ++i) {
            if (!idToIndex.emplace(pointIds[i], static_cast<uint32_t>(i)).second) {
                idToIndex.clear();
                return false;
            }
        }
    }
    return true;
}

bool MeshGeometry::finalize(QVector<PointId> ids, QVector<std::array<double, 3>> coordsMm) {
    pointIds = std::move(ids);
    positionsMm = std::move(coordsMm);
    return finalizeInPlace();
}

MeshGeometry MeshGeometry::fromPoints(
    std::initializer_list<std::pair<PointId, std::array<double, 3>>> points) {
    MeshGeometry g;
    g.pointIds.reserve(qsizetype(points.size()));
    g.positionsMm.reserve(qsizetype(points.size()));
    for (const auto &entry : points) {
        g.pointIds.push_back(entry.first);
        g.positionsMm.push_back(entry.second);
    }
    if (!g.finalizeInPlace()) {
        g.pointIds.clear();
        g.positionsMm.clear();
        g.idToIndex.clear();
    }
    return g;
}

MeshGeometry MeshGeometry::fromSortedMap(const QMap<PointId, std::array<double, 3>> &points) {
    MeshGeometry g;
    g.pointIds.reserve(points.size());
    g.positionsMm.reserve(points.size());
    for (auto it = points.cbegin(); it != points.cend(); ++it) {
        g.pointIds.push_back(it.key());
        g.positionsMm.push_back(it.value());
    }
    if (!g.finalizeInPlace()) {
        g.pointIds.clear();
        g.positionsMm.clear();
        g.idToIndex.clear();
    }
    return g;
}

} // namespace fosd::core
