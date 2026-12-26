#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

namespace fosd {
namespace replay {

class ReplayClock final : public QObject {
    Q_OBJECT
public:
    explicit ReplayClock(QObject *parent = nullptr);

    void setDurationMs(qint64 durationMs);
    qint64 durationMs() const { return m_durationMs; }

    void setSpeed(double speed);
    double speed() const { return m_speed; }

    void setLoop(bool loop);
    bool loop() const { return m_loop; }

    void setPositionMs(qint64 positionMs);
    qint64 positionMs() const;

    bool isRunning() const { return m_timer.isActive(); }

    void start();
    void pause();
    void stop();

signals:
    void tick(qint64 positionMs);
    void finished();

private slots:
    void onTimeout();

private:
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    qint64 m_durationMs = 0;
    qint64 m_anchorPositionMs = 0;
    double m_speed = 1.0;
    bool m_loop = false;
};

} // namespace replay
} // namespace fosd
