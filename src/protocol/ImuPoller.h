#pragma once

#include "core/Datamodel/ImuFrame.h"
#include <QObject>
#include <QTimer>

namespace fosd {
namespace protocol {
namespace detail {

class ImuPoller final : public QObject {
    Q_OBJECT
public:
    explicit ImuPoller(QObject *parent = nullptr);

    void start(int baudRate, int replyTimeoutMs);
    void stop();
    void receive(const QByteArray &bytes);

signals:
    void requestReady(const QByteArray &bytes);
    void sampleReady(const fosd::core::ImuQuaternionSample &sample);
    void frameReady(const fosd::core::ImuFrame &frame);
    void pollError(quint8 address, const QString &message);

private:
    void onTimer();
    void finishRequest();

    QTimer m_timer;
    QByteArray m_buffer;
    core::ImuFrame m_round;
    quint8 m_address = core::ImuFirstAddress;
    quint64 m_sequence = 0;
    int m_validSamples = 0;
    int m_gapMs = 0;
    int m_replyTimeoutMs = 0;
    bool m_waitingForReply = false;
};

} // namespace detail
} // namespace protocol
} // namespace fosd
