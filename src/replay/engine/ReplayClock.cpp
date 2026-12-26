#include "replay/engine/ReplayClock.h"
#include <algorithm>
#include <cmath>

namespace fosd {
namespace replay {
namespace {
constexpr int DefaultTickIntervalMs = 16;
} // namespace

ReplayClock::ReplayClock(QObject *parent) : QObject(parent) {
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(DefaultTickIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &ReplayClock::onTimeout);
}

void ReplayClock::setDurationMs(qint64 durationMs) {
    m_durationMs = std::max<qint64>(0, durationMs);
    m_anchorPositionMs = std::clamp<qint64>(m_anchorPositionMs, 0, m_durationMs);
    if (m_timer.isActive())
        m_elapsed.restart();
}

void ReplayClock::setSpeed(double speed) {
    if (!std::isfinite(speed) || speed <= 0.0)
        return;
    const double clamped = std::clamp(speed, 0.05, 16.0);
    if (m_timer.isActive()) {
        m_anchorPositionMs = positionMs();
        m_elapsed.restart();
    }
    m_speed = clamped;
}

void ReplayClock::setLoop(bool loop) {
    m_loop = loop;
}

void ReplayClock::setPositionMs(qint64 positionMs) {
    m_anchorPositionMs = std::clamp<qint64>(positionMs, 0, m_durationMs);
    if (m_timer.isActive())
        m_elapsed.restart();
}

qint64 ReplayClock::positionMs() const {
    if (!m_timer.isActive() || !m_elapsed.isValid())
        return m_anchorPositionMs;
    const double advanced = double(m_elapsed.elapsed()) * m_speed;
    return std::clamp<qint64>(m_anchorPositionMs + qint64(std::llround(advanced)), 0, m_durationMs);
}

void ReplayClock::start() {
    if (m_timer.isActive())
        return;
    if (m_durationMs > 0 && m_anchorPositionMs >= m_durationMs)
        m_anchorPositionMs = 0;
    m_elapsed.restart();
    m_timer.start();
}

void ReplayClock::pause() {
    if (!m_timer.isActive())
        return;
    m_anchorPositionMs = positionMs();
    m_timer.stop();
}

void ReplayClock::stop() {
    m_timer.stop();
    m_elapsed.invalidate();
    m_anchorPositionMs = 0;
}

void ReplayClock::onTimeout() {
    if (m_durationMs <= 0) {
        m_timer.stop();
        emit tick(0);
        emit finished();
        return;
    }
    const double advanced = double(m_elapsed.elapsed()) * m_speed;
    const qint64 raw = m_anchorPositionMs + qint64(std::llround(advanced));
    if (raw >= m_durationMs) {
        if (m_loop) {
            m_anchorPositionMs = raw % m_durationMs;
            m_elapsed.restart();
            emit tick(m_anchorPositionMs);
        } else {
            m_anchorPositionMs = m_durationMs;
            m_timer.stop();
            emit tick(m_durationMs);
            emit finished();
        }
        return;
    }
    emit tick(raw);
}

} // namespace replay
} // namespace fosd
