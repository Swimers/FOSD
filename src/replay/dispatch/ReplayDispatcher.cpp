#include "replay/dispatch/ReplayDispatcher.h"
#include <QRegularExpression>
#include <cmath>

namespace fosd {
namespace replay {
namespace {

core::FrameSource parseFrameSource(const QString &text) {
    core::FrameSource source;
    if (text.isEmpty()) {
        source.transport = core::TransportKind::Serial;
        source.address = QStringLiteral("replay");
        return source;
    }
    const QStringList parts = text.split(':');
    const QString kind = parts[0].toLower();
    if (kind == QStringLiteral("udp"))
        source.transport = core::TransportKind::Udp;
    else if (kind == QStringLiteral("tcp"))
        source.transport = core::TransportKind::Tcp;
    else
        source.transport = core::TransportKind::Serial;
    if (parts.size() >= 2)
        source.address = parts[1];
    if (parts.size() >= 3) {
        bool ok = false;
        const uint port = parts[2].toUInt(&ok);
        if (ok && port <= 0xFFFF)
            source.port = quint16(port);
    }
    if (source.address.isEmpty())
        source.address = QStringLiteral("replay");
    return source;
}

bool parseWavelengthLabel(const QString &label, quint8 *channel, quint8 *sensor) {
    static const QRegularExpression re(QStringLiteral("^wl_c(\\d+)s(\\d+)$"));
    const auto m = re.match(label);
    if (!m.hasMatch())
        return false;
    bool chOk = false, sOk = false;
    const uint ch = m.captured(1).toUInt(&chOk);
    const uint s = m.captured(2).toUInt(&sOk);
    if (!chOk || !sOk || ch > 0xFF || s > 0xFF)
        return false;
    *channel = quint8(ch);
    *sensor = quint8(s);
    return true;
}

QDateTime resolveFrameUtc(const ReplayFrame &frame, const ReplayMeta &meta) {
    if (meta.startUtc.isValid())
        return meta.startUtc.addMSecs(frame.timestampMs - meta.startTimestampMs).toUTC();
    return QDateTime::currentDateTimeUtc();
}

} // namespace

ReplayDispatcher::ReplayDispatcher(Calculation::CalculationControl *calculation)
    : m_calculation(calculation) {
}

void ReplayDispatcher::setCalculation(Calculation::CalculationControl *calculation) {
    m_calculation = calculation;
}

core::FrameSnapshotPtr ReplayDispatcher::buildSourceSnapshot(const ReplayFrame &frame,
                                                             const ReplayMeta &meta,
                                                             const QString &protocolTag,
                                                             quint64 revision) {
    auto snap = std::make_shared<core::FrameSnapshot>();
    snap->protocolId = protocolTag;
    snap->source = parseFrameSource(frame.source);
    snap->receivedAtUtc = resolveFrameUtc(frame, meta);
    snap->revision = revision;
    return snap;
}

core::FrameSnapshotPtr ReplayDispatcher::buildWavelengthSnapshot(const ReplayFrame &frame,
                                                                 const ReplayMeta &meta,
                                                                 quint64 revision) {
    auto snap = std::make_shared<core::FrameSnapshot>();
    snap->protocolId = QStringLiteral("fosd.replay.wavelength");
    snap->source = parseFrameSource(frame.source);
    snap->receivedAtUtc = resolveFrameUtc(frame, meta);
    snap->revision = revision;

    auto wl = std::make_shared<core::WavelengthFrame>();
    wl->version = 1;
    wl->dataType = 0;
    wl->sequence = quint32(frame.index + 1);
    wl->recordCount = quint16(frame.wavelengths.size());
    wl->records.reserve(frame.wavelengths.size());
    for (int i = 0; i < frame.wavelengths.size(); ++i) {
        core::WavelengthRecord rec;
        rec.channel = 0;
        rec.sensor = quint8(i & 0xFF);
        if (i < meta.wavelengthLabels.size()) {
            quint8 ch = 0, s = 0;
            if (parseWavelengthLabel(meta.wavelengthLabels[i], &ch, &s)) {
                rec.channel = ch;
                rec.sensor = s;
            }
        }
        rec.wavelength = float(frame.wavelengths[i]);
        wl->records.append(rec);
    }
    snap->data = std::move(wl);
    return snap;
}

ReplayMode ReplayDispatcher::dispatch(const ReplayFrame &frame, const ReplayMeta &meta,
                                      ReplayMode requestedMode, quint64 revision,
                                      const ImuSampleCallback &imuCallback, QString *error) {
    if (error)
        error->clear();

    if (meta.kind == ReplaySourceKind::Imu) {
        if (imuCallback) {
            for (const auto &sample : frame.imuSamples)
                imuCallback(sample);
        }
        if (m_calculation && frame.imuFrame) {
            auto snap = std::make_shared<core::FrameSnapshot>(*frame.imuFrame);
            snap->protocolId = QStringLiteral("fosd.replay.imu");
            snap->revision = revision;
            m_calculation->submitReplayFrame(snap);
        }
        return ReplayMode::Auto;
    }

    const QString activeAlg = m_calculation ? m_calculation->activeAlgorithmId() : QString();
    const ReplayMode mode = meta.resolvedMode(requestedMode, activeAlg);
    if (!m_calculation)
        return mode;

    switch (mode) {
        case ReplayMode::NodeDof: {
            if (!meta.hasNodeDof || frame.nodeDofs.isEmpty()) {
                if (error)
                    *error = QStringLiteral("Replay frame has no node DOF data");
                return mode;
            }
            const auto source =
                buildSourceSnapshot(frame, meta, QStringLiteral("fosd.replay.nodedof"), revision);
            m_calculation->submitReplayDofs(source, meta.algorithmId, frame.nodeDofs);
            return mode;
        }
        case ReplayMode::Strain: {
            if (!meta.hasStrain || frame.strains.isEmpty()) {
                if (error)
                    *error = QStringLiteral("Replay frame has no strain data");
                return mode;
            }
            const auto source =
                buildSourceSnapshot(frame, meta, QStringLiteral("fosd.replay.strain"), revision);
            m_calculation->submitReplayStrain(source, frame.strains);
            return mode;
        }
        case ReplayMode::Wavelength:
        case ReplayMode::Auto: {
            if (!meta.hasWavelength || frame.wavelengths.isEmpty()) {
                if (error)
                    *error = QStringLiteral("Replay frame has no wavelength data");
                return mode;
            }
            const auto snap = buildWavelengthSnapshot(frame, meta, revision);
            m_calculation->submitReplayFrame(snap);
            return ReplayMode::Wavelength;
        }
    }
    return mode;
}

} // namespace replay
} // namespace fosd
