#pragma once

#include "replay/dispatch/ReplayDispatcher.h"
#include "replay/engine/ReplayClock.h"
#include "replay/interfaces/IReplayReader.h"
#include <QObject>
#include <memory>

namespace fosd {
namespace replay {

class ReplayControl final : public QObject {
    Q_OBJECT
public:
    explicit ReplayControl(Calculation::CalculationControl *calculation = nullptr,
                           QObject *parent = nullptr);
    ~ReplayControl() override;

    void setCalculation(Calculation::CalculationControl *calculation);

    bool load(const QString &path, QString *error = nullptr);
    void unload();

    bool play(QString *error = nullptr);
    void pause();
    bool togglePlayPause(QString *error = nullptr);
    void stop();
    bool stepBy(qint64 deltaFrames, QString *error = nullptr);
    bool seekToFrame(qint64 index, QString *error = nullptr);
    bool seekToTime(qint64 positionMs, QString *error = nullptr);

    void setMode(ReplayMode mode);
    void setSpeed(double speed);
    void setLoop(bool loop);

    bool isLoaded() const { return bool(m_reader) && m_reader->isOpen(); }
    bool isActive() const {
        return m_state == PlaybackState::Playing || m_state == PlaybackState::Paused;
    }
    bool isPlaying() const { return m_state == PlaybackState::Playing; }
    PlaybackState state() const { return m_state; }
    ReplayMode mode() const { return m_mode; }
    ReplayMode resolvedMode() const;
    double speed() const { return m_clock.speed(); }
    bool loop() const { return m_clock.loop(); }
    qint64 frameIndex() const { return m_frameIndex; }
    qint64 positionMs() const { return m_positionMs; }
    const ReplayMeta &meta() const { return m_meta; }
    ReplayStatus status() const;

    // Optional: re-dispatch current frame (e.g., after model reload).
    bool dispatchCurrentFrame(QString *error = nullptr);

signals:
    void statusChanged();
    void frameChanged(qint64 index, qint64 positionMs, qint64 totalFrames);
    void errorOccurred(const fosd::replay::ReplayError &error);
    void imuSampleReplayed(const fosd::core::ImuQuaternionSample &sample);

private slots:
    void onClockTick(qint64 positionMs);
    void onClockFinished();

private:
    bool dispatchIndex(qint64 index, bool updateClock, QString *error);
    void emitError(const QString &operation, const QString &message);

    ReplayDispatcher m_dispatcher;
    ReplayClock m_clock;
    std::unique_ptr<IReplayReader> m_reader;
    ReplayMeta m_meta;
    PlaybackState m_state = PlaybackState::Unloaded;
    ReplayMode m_mode = ReplayMode::Auto;
    qint64 m_frameIndex = -1;
    qint64 m_positionMs = 0;
    quint64 m_dispatchRevision = 0;
    QString m_lastError;
};

} // namespace replay
} // namespace fosd
