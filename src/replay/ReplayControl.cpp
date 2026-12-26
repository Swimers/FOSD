#include "replay/ReplayControl.h"
#include "replay/readers/ReplayReaderFactory.h"
#include <algorithm>

namespace fosd {
namespace replay {

ReplayControl::ReplayControl(Calculation::CalculationControl *calculation, QObject *parent)
    : QObject(parent), m_dispatcher(calculation) {
    qRegisterMetaType<ReplayError>("fosd::replay::ReplayError");
    qRegisterMetaType<ReplayMode>("fosd::replay::ReplayMode");
    qRegisterMetaType<PlaybackState>("fosd::replay::PlaybackState");
    qRegisterMetaType<ReplayStatus>("fosd::replay::ReplayStatus");

    connect(&m_clock, &ReplayClock::tick, this, &ReplayControl::onClockTick);
    connect(&m_clock, &ReplayClock::finished, this, &ReplayControl::onClockFinished);
}

ReplayControl::~ReplayControl() {
    unload();
}

void ReplayControl::setCalculation(Calculation::CalculationControl *calculation) {
    m_dispatcher.setCalculation(calculation);
}

ReplayMode ReplayControl::resolvedMode() const {
    return m_meta.resolvedMode(m_mode);
}

ReplayStatus ReplayControl::status() const {
    ReplayStatus s;
    s.state = m_state;
    s.meta = m_meta;
    s.mode = m_mode;
    s.speed = m_clock.speed();
    s.loop = m_clock.loop();
    s.frameIndex = m_frameIndex;
    s.positionMs = m_positionMs;
    s.error = m_lastError;
    return s;
}

bool ReplayControl::load(const QString &path, QString *error) {
    unload();
    QString err;
    auto reader = createReplayReader(path, &err);
    if (!reader || !reader->open(path, &err)) {
        m_lastError = err;
        if (error)
            *error = err;
        emitError(QStringLiteral("load"), err);
        return false;
    }

    m_meta = reader->meta();
    ReplayFrame probe;
    if (!reader->readFrameAt(0, &probe, &err)) {
        reader->close();
        m_meta = ReplayMeta();
        m_lastError = err;
        if (error)
            *error = err;
        emitError(QStringLiteral("load"), err);
        return false;
    }

    m_reader = std::move(reader);
    m_clock.setDurationMs(m_meta.durationMs);
    m_clock.setPositionMs(0);
    m_frameIndex = 0;
    m_positionMs = 0;
    m_dispatchRevision = 0;
    m_lastError.clear();
    if (!m_meta.supportsMode(m_mode))
        m_mode = ReplayMode::Auto;
    m_state = PlaybackState::Ready;
    emit statusChanged();
    emit frameChanged(m_frameIndex, m_positionMs, m_meta.frameCount);
    return true;
}

void ReplayControl::unload() {
    m_clock.stop();
    if (m_reader) {
        m_reader->close();
        m_reader.reset();
    }
    const bool changed = (m_state != PlaybackState::Unloaded || !m_meta.path.isEmpty());
    m_meta = ReplayMeta();
    m_state = PlaybackState::Unloaded;
    m_frameIndex = -1;
    m_positionMs = 0;
    m_dispatchRevision = 0;
    m_lastError.clear();
    if (changed) {
        emit statusChanged();
        emit frameChanged(-1, 0, 0);
    }
}

bool ReplayControl::play(QString *error) {
    if (!isLoaded()) {
        const QString err = QStringLiteral("No replay file loaded");
        if (error)
            *error = err;
        return false;
    }
    if (m_state == PlaybackState::Playing)
        return true;
    if (m_frameIndex < 0 || m_frameIndex >= m_meta.frameCount - 1) {
        m_frameIndex = 0;
        m_positionMs = 0;
        m_clock.setPositionMs(0);
    }
    m_state = PlaybackState::Playing;
    QString err;
    if (!dispatchIndex(m_frameIndex, false, &err)) {
        m_state = PlaybackState::Ready;
        m_lastError = err;
        if (error)
            *error = err;
        emitError(QStringLiteral("play"), err);
        emit statusChanged();
        return false;
    }
    m_lastError.clear();
    m_clock.start();
    emit statusChanged();
    return true;
}

void ReplayControl::pause() {
    if (m_state != PlaybackState::Playing)
        return;
    m_clock.pause();
    m_positionMs = m_clock.positionMs();
    m_state = PlaybackState::Paused;
    emit statusChanged();
}

bool ReplayControl::togglePlayPause(QString *error) {
    if (m_state == PlaybackState::Playing) {
        pause();
        return true;
    }
    return play(error);
}

void ReplayControl::stop() {
    if (!isLoaded())
        return;
    m_clock.stop();
    m_frameIndex = 0;
    m_positionMs = 0;
    m_state = PlaybackState::Ready;
    m_lastError.clear();
    emit statusChanged();
    emit frameChanged(m_frameIndex, m_positionMs, m_meta.frameCount);
}

bool ReplayControl::stepBy(qint64 deltaFrames, QString *error) {
    if (!isLoaded()) {
        const QString err = QStringLiteral("No replay file loaded");
        if (error)
            *error = err;
        return false;
    }
    if (m_state == PlaybackState::Playing)
        pause();
    const qint64 target = std::clamp<qint64>(m_frameIndex + deltaFrames, 0, m_meta.frameCount - 1);
    if (!dispatchIndex(target, true, error))
        return false;
    if (m_state == PlaybackState::Ready)
        m_state = PlaybackState::Paused;
    emit statusChanged();
    return true;
}

bool ReplayControl::seekToFrame(qint64 index, QString *error) {
    if (!isLoaded()) {
        const QString err = QStringLiteral("No replay file loaded");
        if (error)
            *error = err;
        return false;
    }
    const qint64 target = std::clamp<qint64>(index, 0, m_meta.frameCount - 1);
    if (!dispatchIndex(target, true, error))
        return false;
    emit statusChanged();
    return true;
}

bool ReplayControl::seekToTime(qint64 positionMs, QString *error) {
    if (!isLoaded()) {
        const QString err = QStringLiteral("No replay file loaded");
        if (error)
            *error = err;
        return false;
    }
    const qint64 clampedPos = std::clamp<qint64>(positionMs, 0, m_meta.durationMs);
    const qint64 idx = m_reader->findIndexByTime(m_meta.startTimestampMs + clampedPos);
    if (idx < 0)
        return false;
    m_positionMs = clampedPos;
    m_clock.setPositionMs(clampedPos);
    if (!dispatchIndex(idx, false, error))
        return false;
    emit statusChanged();
    return true;
}

void ReplayControl::setMode(ReplayMode mode) {
    if (m_mode == mode)
        return;
    if (isLoaded() && !m_meta.supportsMode(mode))
        return;
    m_mode = mode;
    emit statusChanged();
    if (isLoaded() && m_frameIndex >= 0 && m_state != PlaybackState::Unloaded) {
        QString err;
        dispatchIndex(m_frameIndex, false, &err);
    }
}

void ReplayControl::setSpeed(double speed) {
    m_clock.setSpeed(speed);
    emit statusChanged();
}

void ReplayControl::setLoop(bool loop) {
    m_clock.setLoop(loop);
    emit statusChanged();
}

bool ReplayControl::dispatchCurrentFrame(QString *error) {
    if (!isLoaded() || m_frameIndex < 0)
        return false;
    return dispatchIndex(m_frameIndex, false, error);
}

void ReplayControl::onClockTick(qint64 positionMs) {
    if (!isLoaded() || m_state != PlaybackState::Playing)
        return;
    const qint64 targetIdx = m_reader->findIndexByTime(m_meta.startTimestampMs + positionMs);
    m_positionMs = positionMs;
    if (targetIdx >= 0 && targetIdx != m_frameIndex) {
        QString err;
        if (!dispatchIndex(targetIdx, false, &err)) {
            pause();
            m_lastError = err;
            emitError(QStringLiteral("tick"), err);
            return;
        }
    } else {
        emit frameChanged(m_frameIndex, m_positionMs, m_meta.frameCount);
    }
}

void ReplayControl::onClockFinished() {
    if (!isLoaded())
        return;
    m_positionMs = m_meta.durationMs;
    const qint64 lastIdx = m_meta.frameCount - 1;
    if (lastIdx >= 0 && m_frameIndex != lastIdx) {
        QString err;
        dispatchIndex(lastIdx, false, &err);
    }
    m_state = PlaybackState::Ready;
    emit statusChanged();
    emit frameChanged(m_frameIndex, m_positionMs, m_meta.frameCount);
}

bool ReplayControl::dispatchIndex(qint64 index, bool updateClock, QString *error) {
    ReplayFrame frame;
    QString err;
    if (!m_reader->readFrameAt(index, &frame, &err)) {
        m_lastError = err;
        if (error)
            *error = err;
        emitError(QStringLiteral("read"), err);
        return false;
    }
    m_frameIndex = index;
    if (updateClock) {
        m_positionMs =
            std::clamp<qint64>(frame.timestampMs - m_meta.startTimestampMs, 0, m_meta.durationMs);
        m_clock.setPositionMs(m_positionMs);
    }
    const quint64 rev = ++m_dispatchRevision;
    m_dispatcher.dispatch(
        frame, m_meta, m_mode, rev,
        [this](const core::ImuQuaternionSample &sample) { emit imuSampleReplayed(sample); }, &err);
    if (!err.isEmpty()) {
        m_lastError = err;
        if (error)
            *error = err;
        emitError(QStringLiteral("dispatch"), err);
        return false;
    }
    emit frameChanged(m_frameIndex, m_positionMs, m_meta.frameCount);
    return true;
}

void ReplayControl::emitError(const QString &operation, const QString &message) {
    ReplayError e;
    e.operation = operation;
    e.message = message;
    e.path = m_meta.path;
    emit errorOccurred(e);
}

} // namespace replay
} // namespace fosd
