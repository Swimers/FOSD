#include "storage/session/InterrogatorFrameAssembler.h"

namespace fosd {
namespace storage {

InterrogatorFrameAssembler::InterrogatorFrameAssembler(int maxPendingFrames)
    : m_maxPendingFrames(maxPendingFrames > 0 ? maxPendingFrames : DefaultMaxPendingFrames) {
}

void InterrogatorFrameAssembler::reset(InterrogatorFields fields) {
    m_fields = fields;
    m_pending.clear();
}

bool InterrogatorFrameAssembler::slotComplete(const PendingSlot &slot) const {
    const bool needFrame = m_fields.testFlag(InterrogatorField::Wavelength) ||
                           (m_fields.testFlag(InterrogatorField::Source) && !slot.hasFrame &&
                            !slot.hasCalibrated && !slot.hasResult);
    if (needFrame && !slot.hasFrame)
        return false;
    if (m_fields.testFlag(InterrogatorField::Strain) && !slot.hasCalibrated)
        return false;
    if (m_fields.testFlag(InterrogatorField::NodeDof) && !slot.hasResult)
        return false;
    return slot.hasFrame || slot.hasCalibrated || slot.hasResult;
}

bool InterrogatorFrameAssembler::isComplete(const InterrogatorRowData &row) const {
    PendingSlot slot;
    slot.data = row;
    slot.hasFrame = bool(row.frame);
    slot.hasCalibrated = bool(row.calibrated);
    slot.hasResult = bool(row.result);
    return slotComplete(slot);
}

InterrogatorFrameAssembler::PendingSlot &InterrogatorFrameAssembler::ensureSlot(
    quint64 revision, const core::FrameSnapshotPtr &srcFrame, const QDateTime &sessionStartUtc,
    QVector<InterrogatorRowData> &ready) {
    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i].revision == revision)
            return m_pending[i];
    }

    while (m_pending.size() >= m_maxPendingFrames) {
        ready.append(std::move(m_pending.first().data));
        m_pending.removeFirst();
    }

    PendingSlot slot;
    slot.revision = revision;
    slot.data.frame = srcFrame;
    if (srcFrame && srcFrame->receivedAtUtc.isValid() && sessionStartUtc.isValid())
        slot.data.timestampMs = sessionStartUtc.msecsTo(srcFrame->receivedAtUtc.toUTC());
    else
        slot.data.timestampMs = 0;
    m_pending.append(std::move(slot));
    return m_pending.last();
}

QVector<InterrogatorRowData> InterrogatorFrameAssembler::collectCompletedUpTo(int index) {
    QVector<InterrogatorRowData> ready;
    if (index < 0 || index >= m_pending.size())
        return ready;
    if (!slotComplete(m_pending[index]))
        return ready;
    // Emit this slot and any older uncompleted slots in order so timestamps remain monotonic.
    for (int i = 0; i <= index; ++i)
        ready.append(std::move(m_pending[i].data));
    m_pending.erase(m_pending.begin(), m_pending.begin() + index + 1);
    return ready;
}

QVector<InterrogatorRowData> InterrogatorFrameAssembler::addWavelengthFrame(
    const core::FrameSnapshotPtr &frame, const QDateTime &sessionStartUtc) {
    QVector<InterrogatorRowData> ready;
    if (!frame)
        return ready;
    const bool wantsFrame = m_fields.testFlag(InterrogatorField::Wavelength) ||
                            m_fields.testFlag(InterrogatorField::Source) ||
                            (!m_fields.testFlag(InterrogatorField::Strain) &&
                             !m_fields.testFlag(InterrogatorField::NodeDof));
    if (!wantsFrame)
        return ready;

    PendingSlot &slot = ensureSlot(frame->revision, frame, sessionStartUtc, ready);
    slot.data.frame = frame;
    slot.hasFrame = true;

    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i].revision == frame->revision) {
            ready.append(collectCompletedUpTo(i));
            break;
        }
    }
    return ready;
}

QVector<InterrogatorRowData> InterrogatorFrameAssembler::addCalibratedData(
    const core::CalibratedDataPtr &data, const QDateTime &sessionStartUtc) {
    QVector<InterrogatorRowData> ready;
    if (!data || !data->sourceFrame || !m_fields.testFlag(InterrogatorField::Strain))
        return ready;

    const quint64 rev = data->sourceFrame->revision;
    PendingSlot &slot = ensureSlot(rev, data->sourceFrame, sessionStartUtc, ready);
    slot.data.calibrated = data;
    slot.hasCalibrated = true;

    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i].revision == rev) {
            ready.append(collectCompletedUpTo(i));
            break;
        }
    }
    return ready;
}

QVector<InterrogatorRowData> InterrogatorFrameAssembler::addResult(
    const core::CalculationResultPtr &result, const QDateTime &sessionStartUtc) {
    QVector<InterrogatorRowData> ready;
    if (!result || !result->sourceFrame || !m_fields.testFlag(InterrogatorField::NodeDof))
        return ready;
    if (result->geometrySource == core::GeometrySource::SurfacePositions &&
        result->nodeDofs.isEmpty())
        return ready;

    const quint64 rev = result->sourceFrame->revision;
    PendingSlot &slot = ensureSlot(rev, result->sourceFrame, sessionStartUtc, ready);
    slot.data.result = result;
    slot.hasResult = true;

    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i].revision == rev) {
            ready.append(collectCompletedUpTo(i));
            break;
        }
    }
    return ready;
}

QVector<InterrogatorRowData> InterrogatorFrameAssembler::drainAll() {
    QVector<InterrogatorRowData> ready;
    ready.reserve(m_pending.size());
    for (auto &slot : m_pending)
        ready.append(std::move(slot.data));
    m_pending.clear();
    return ready;
}

} // namespace storage
} // namespace fosd
