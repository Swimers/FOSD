#pragma once

#include <QMap>
#include <QMetaType>
#include <QVector>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <unordered_map>
#include <utility>

namespace fosd::core {

using PointId = qint64;
using ExternalPointMap = QMap<PointId, std::array<double, 3>>;
static_assert(sizeof(std::array<double, 3>) == 3 * sizeof(double),
              "Point triples must be tightly packed");

// Immutable contiguous static mesh geometry stored in model-definition order.
// Static coordinates are stored strictly as QVector<std::array<double, 3>> in mm.
// When pointIds[i] == PointId(i) for all i, contiguousZeroBased is true and
// ID lookup is O(1) without building idToIndex.
struct MeshGeometry {
    QVector<PointId> pointIds;
    QVector<std::array<double, 3>> positionsMm;
    bool contiguousZeroBased = true;
    std::unordered_map<PointId, uint32_t> idToIndex;

    size_t vertexCount() const { return size_t(pointIds.size()); }
    bool isEmpty() const { return pointIds.isEmpty(); }
    bool isValid() const;
    bool indexOf(PointId id, uint32_t &outIndex) const;
    bool contains(PointId id) const {
        uint32_t index = 0;
        return indexOf(id, index);
    }
    bool positionByIndex(uint32_t index, std::array<double, 3> &outMm) const;
    bool positionById(PointId id, std::array<double, 3> &outMm) const;

    // Validates non-negative unique pointIds, matching lengths and finite coordinates.
    // Recomputes contiguousZeroBased and populates idToIndex only when sparse/reordered.
    bool finalize(QVector<PointId> ids, QVector<std::array<double, 3>> coordsMm);
    bool finalizeInPlace();

    static MeshGeometry fromPoints(
        std::initializer_list<std::pair<PointId, std::array<double, 3>>> points);
    static MeshGeometry fromSortedMap(const QMap<PointId, std::array<double, 3>> &points);
};

using MeshGeometryPtr = std::shared_ptr<const MeshGeometry>;

} // namespace fosd::core

Q_DECLARE_METATYPE(fosd::core::MeshGeometry)
Q_DECLARE_METATYPE(fosd::core::MeshGeometryPtr)
Q_DECLARE_METATYPE(fosd::core::ExternalPointMap)
