#include "DeformationStatistics.h"

#include <algorithm>
#include <cmath>

namespace fosd::core {

bool DeformationStatistics::rangeForField(int fieldIndex, bool absolute,
                                          double &outMin, double &outMax) const {
    if (!valid)
        return false;
    if (fieldIndex >= 0 && fieldIndex < 3) {
        if (absolute) {
            const double lo = minMm[size_t(fieldIndex)];
            const double hi = maxMm[size_t(fieldIndex)];
            outMax = maxAbsMm[size_t(fieldIndex)];
            outMin = (lo <= 0.0 && hi >= 0.0) ? 0.0 : std::min(std::abs(lo), std::abs(hi));
        } else {
            outMin = minMm[size_t(fieldIndex)];
            outMax = maxMm[size_t(fieldIndex)];
        }
        return std::isfinite(outMin) && std::isfinite(outMax);
    }
    if (fieldIndex == 3) {
        outMin = minMagnitudeMm;
        outMax = maxMagnitudeMm;
        return std::isfinite(outMin) && std::isfinite(outMax);
    }
    return false;
}

void DeformationStatisticsCache::store(const DeformationStatisticsPtr &stats) {
    if (!stats || !stats->valid)
        return;
    QWriteLocker lock(&m_lock);
    // Reject stale asynchronous reductions from earlier models, configs or frames.
    if (m_latest) {
        if (stats->modelRevision < m_latest->modelRevision)
            return;
        if (stats->modelRevision == m_latest->modelRevision) {
            if (stats->configurationRevision < m_latest->configurationRevision)
                return;
            if (stats->configurationRevision == m_latest->configurationRevision) {
                if (stats->resultRevision < m_latest->resultRevision)
                    return;
                if (stats->resultRevision == m_latest->resultRevision &&
                    int(stats->precision) < int(m_latest->precision))
                    return;
            }
        }
    }
    m_latest = stats;
}

DeformationStatisticsPtr DeformationStatisticsCache::find(quint64 modelRev, quint64 configRev,
                                                          quint64 resultRev,
                                                          StatPrecision minPrecision) const {
    QReadLocker lock(&m_lock);
    if (m_latest && m_latest->matchesResult(modelRev, configRev, resultRev, minPrecision))
        return m_latest;
    return nullptr;
}

DeformationStatisticsPtr DeformationStatisticsCache::latest() const {
    QReadLocker lock(&m_lock);
    return m_latest;
}

void DeformationStatisticsCache::clear() {
    QWriteLocker lock(&m_lock);
    m_latest.reset();
}

} // namespace fosd::core
