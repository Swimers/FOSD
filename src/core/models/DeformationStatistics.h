#pragma once

#include <QReadWriteLock>
#include <array>
#include <cstdint>
#include <memory>

namespace fosd::core {

enum class StatPrecision { Float, Double };

// Immutable physical displacement statistics (display scale = 1.0).
// Never substitute single-axis extrema, normalized ranges or bounds padding
// for maxMagnitudeMm.
// For rangeForField() with absolute == true on axes 0..2, when lo <= 0 <= hi,
// outMin is the interval-hull lower bound 0.0 (not necessarily an attained sample).
struct DeformationStatistics {
    bool valid = false;
    quint64 modelRevision = 0;
    quint64 configurationRevision = 0;
    quint64 resultRevision = 0;
    StatPrecision precision = StatPrecision::Double;
    std::array<double, 3> minMm{{0.0, 0.0, 0.0}};
    std::array<double, 3> maxMm{{0.0, 0.0, 0.0}};
    std::array<double, 3> maxAbsMm{{0.0, 0.0, 0.0}};
    double minMagnitudeMm = 0.0;
    double maxMagnitudeMm = 0.0;

    bool matchesResult(quint64 modelRev, quint64 configRev, quint64 resultRev,
                       StatPrecision minPrecision = StatPrecision::Float) const {
        if (!valid || modelRevision != modelRev || configurationRevision != configRev ||
            resultRevision != resultRev)
            return false;
        return int(precision) >= int(minPrecision);
    }

    bool rangeForField(int fieldIndex, bool absolute, double &outMin, double &outMax) const;
};

using DeformationStatisticsPtr = std::shared_ptr<const DeformationStatistics>;

// Thread-safe immutable cache for frame-level displacement statistics.
// Keeps CalculationResult strictly const after publication while allowing GPU
// or background CPU reductions to share statistics across UI and coloring.
class DeformationStatisticsCache final {
public:
    void store(const DeformationStatisticsPtr &stats);
    DeformationStatisticsPtr find(quint64 modelRev, quint64 configRev, quint64 resultRev,
                                  StatPrecision minPrecision = StatPrecision::Float) const;
    DeformationStatisticsPtr latest() const;
    void clear();

private:
    mutable QReadWriteLock m_lock;
    DeformationStatisticsPtr m_latest;
};

using DeformationStatisticsCachePtr = std::shared_ptr<DeformationStatisticsCache>;

} // namespace fosd::core
