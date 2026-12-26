#pragma once

#include "storage/formats/InterrogatorFormat.h"
#include <QVector>

namespace fosd {
namespace storage {

// Correlates staged interrogator payloads (wavelength frame, calibrated strain,
// solved node DOFs) by source frame revision so each frame becomes a single row.
class InterrogatorFrameAssembler {
public:
    static constexpr int DefaultMaxPendingFrames = 16;

    explicit InterrogatorFrameAssembler(int maxPendingFrames = DefaultMaxPendingFrames);

    void reset(InterrogatorFields fields);

    QVector<InterrogatorRowData> addWavelengthFrame(const core::FrameSnapshotPtr &frame,
                                                    const QDateTime &sessionStartUtc);
    QVector<InterrogatorRowData> addCalibratedData(const core::CalibratedDataPtr &data,
                                                   const QDateTime &sessionStartUtc);
    QVector<InterrogatorRowData> addResult(const core::CalculationResultPtr &result,
                                           const QDateTime &sessionStartUtc);
    QVector<InterrogatorRowData> drainAll();

    bool isComplete(const InterrogatorRowData &row) const;

private:
    struct PendingSlot {
        quint64 revision = 0;
        InterrogatorRowData data;
        bool hasFrame = false;
        bool hasCalibrated = false;
        bool hasResult = false;
    };

    PendingSlot &ensureSlot(quint64 revision, const core::FrameSnapshotPtr &srcFrame,
                            const QDateTime &sessionStartUtc, QVector<InterrogatorRowData> &ready);
    QVector<InterrogatorRowData> collectCompletedUpTo(int index);
    bool slotComplete(const PendingSlot &slot) const;

    InterrogatorFields m_fields;
    int m_maxPendingFrames = DefaultMaxPendingFrames;
    QVector<PendingSlot> m_pending;
};

} // namespace storage
} // namespace fosd
