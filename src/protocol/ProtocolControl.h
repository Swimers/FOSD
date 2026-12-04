#pragma once
#include "IFrameParser.h"
#include "communication/ConnectControl.h"
#include "core/Datamodel/FrameRepository.h"
#include "core/Datamodel/ImuFrame.h"
#include <QObject>
#include <QThread>
#include <functional>

namespace fosd {
namespace communication {
class ConnectControl;
}

namespace protocol {
struct ProtocolError {
    communication::Channel channel = communication::Channel::Serial;
    communication::Endpoint peer;
    QString protocolId;
    QString message;
    quint8 imuAddress = 0;
};

using ParserFactory = std::function<FrameParsers()>;

namespace detail {
class ImuPoller;
class ProtocolWorker final : public QObject {
    Q_OBJECT
public:
    ProtocolWorker(ParserFactory factory, std::shared_ptr<core::FrameRepository> repository,
                   std::shared_ptr<core::FrameRepository> imuRepository);
public slots:
    void initialize();
    void parseFrame(fosd::communication::Channel channel, const QByteArray &packet,
                    const fosd::communication::Endpoint &peer);
    void startImuAcquisition(const QString &portName, int baudRate, int replyTimeoutMs);
    void stopImuAcquisition();
signals:
    void frameParsed(const fosd::core::FrameSnapshotPtr &snapshot);
    void errorOccurred(const fosd::protocol::ProtocolError &error);
    void imuFrameReady(const fosd::core::FrameSnapshotPtr &snapshot);
    void imuSampleReady(const fosd::core::ImuQuaternionSample &sample);
    void imuStateChanged(fosd::communication::ConnectionState state);
    void imuErrorOccurred(const fosd::protocol::ProtocolError &error);

private:
    void publishImuFrame(const core::ImuFrame &frame);
    void reportImuError(const QString &message, quint8 address = 0);

    ParserFactory m_factory;
    FrameParsers m_parsers;
    std::shared_ptr<core::FrameRepository> m_repository;
    std::shared_ptr<core::FrameRepository> m_imuRepository;
    communication::Serialport *m_imuSerial = nullptr;
    ImuPoller *m_imuPoller = nullptr;
    QString m_imuPortName;
    int m_imuBaudRate = 0;
    int m_imuReplyTimeoutMs = 0;
};
} // namespace detail

// Create/destroy on the caller thread. Owns communication and the shared worker
// thread. Both factories, I/O, decoding, parsing and publishing run on m_thread.
// storage consumes frameParsed for every frame; visualization reads latest().
class ProtocolControl final : public QObject {
    Q_OBJECT
public:
    explicit ProtocolControl(
        QObject *parent = nullptr, ParserFactory factory = ParserFactory(),
        communication::DecoderFactory decoderFactory = communication::DecoderFactory());
    ~ProtocolControl() override;

    core::FrameRepositoryPtr dataModel() const {
        return m_repository;
    }
    core::FrameRepositoryPtr imuDataModel() const {
        return m_imuRepository;
    }
    communication::ConnectControl &communication() const {
        return *m_communication;
    }

    void parseFrame(communication::Channel channel, const QByteArray &packet,
                    const communication::Endpoint &peer = communication::Endpoint());
    // Dedicated hub port, 8N1. Start/stop are asynchronous and leave the
    // regular ConnectControl serial channel and its decoder alone.
    void startImuAcquisition(const QString &portName, int baudRate = 9600,
                             int replyTimeoutMs = 100);
    void stopImuAcquisition();
signals:
    void frameParsed(const fosd::core::FrameSnapshotPtr &snapshot);
    void errorOccurred(const fosd::protocol::ProtocolError &error);
    void imuFrameReady(const fosd::core::FrameSnapshotPtr &snapshot);
    void imuSampleReady(const fosd::core::ImuQuaternionSample &sample);
    void imuStateChanged(fosd::communication::ConnectionState state);
    void imuErrorOccurred(const fosd::protocol::ProtocolError &error);
    void requestParse(fosd::communication::Channel channel, const QByteArray &packet,
                      const fosd::communication::Endpoint &peer);

private:
    Q_SIGNAL void requestStartImuAcquisition(const QString &portName, int baudRate, int replyTimeoutMs);
    Q_SIGNAL void requestStopImuAcquisition();

    std::shared_ptr<core::FrameRepository> m_repository;
    std::shared_ptr<core::FrameRepository> m_imuRepository;
    QThread m_thread;
    detail::ProtocolWorker *m_worker = nullptr;

    std::unique_ptr<communication::ConnectControl> m_communication;
};

} // namespace protocol
} // namespace fosd
Q_DECLARE_METATYPE(fosd::protocol::ProtocolError);
