#include "ProtocolControl.h"
#include "ImuPoller.h"
#include "communication/ConnectControl.h"
#include "communication/Serialport.h"
#include <QDateTime>
#include <utility>

namespace fosd {
namespace protocol {
namespace {
const QString ImuProtocolId = QStringLiteral("wit-modbus-rtu");

core::TransportKind transportKind(communication::Channel channel) {
    switch (channel) {
        case communication::Channel::Udp:
            return core::TransportKind::Udp;
        case communication::Channel::Tcp:
            return core::TransportKind::Tcp;
        case communication::Channel::Serial:
            return core::TransportKind::Serial;
    }
    return core::TransportKind::Serial;
}
} // namespace
namespace detail {
ProtocolWorker::ProtocolWorker(ParserFactory factory,
                               std::shared_ptr<core::FrameRepository> repository,
                               std::shared_ptr<core::FrameRepository> imuRepository)
    : m_factory(std::move(factory)), m_repository(std::move(repository)),
      m_imuRepository(std::move(imuRepository)) {
}

void ProtocolWorker::initialize() {
    m_parsers = m_factory();
    m_factory = ParserFactory();

    m_imuSerial = new communication::Serialport(this);
    m_imuPoller = new ImuPoller(this);
    connect(m_imuSerial, &communication::Serialport::bytesReceived, m_imuPoller, &ImuPoller::receive);
    connect(m_imuSerial, &communication::Serialport::stateChanged, this,
            [this](communication::ConnectionState state) {
                if (state == communication::ConnectionState::Connected) {
                    m_imuPoller->start(m_imuBaudRate, m_imuReplyTimeoutMs);
                } else if (state == communication::ConnectionState::Closed) {
                    m_imuPoller->stop();
                    m_imuRepository->clear();
                }
                emit imuStateChanged(state);
            });
    connect(m_imuSerial, &communication::Serialport::errorOccurred, this,
            [this](const communication::CommunicationError &error) { reportImuError(error.message); });
    connect(m_imuPoller, &ImuPoller::requestReady, this,
            [this](const QByteArray &request) { m_imuSerial->send(request); });
    connect(m_imuPoller, &ImuPoller::frameReady, this, &ProtocolWorker::publishImuFrame);
    connect(m_imuPoller, &ImuPoller::sampleReady, this, &ProtocolWorker::imuSampleReady);
    connect(m_imuPoller, &ImuPoller::pollError, this, [this](quint8 address, const QString &message) {
        reportImuError(tr("IMU 0x%1: %2").arg(address, 2, 16, QLatin1Char('0')).arg(message), address);
    });
}

void ProtocolWorker::parseFrame(communication::Channel channel, const QByteArray &packet,
                                const communication::Endpoint &peer) {
    ProtocolError error;
    error.channel = channel;
    error.peer = peer;
    for (const std::unique_ptr<IFrameParser> &parser : m_parsers) {
        if (!parser || !parser->matches(packet))
            continue;

        error.protocolId = parser->protocolId();
        core::FrameDataPtr data = parser->parse(packet, &error.message);

        if (!data) {
            if (error.message.isEmpty())
                error.message = QStringLiteral("Parser returned no data");
            emit errorOccurred(error);
            return;
        }

        core::FrameSnapshot snapshot;
        snapshot.protocolId = error.protocolId;
        snapshot.source.transport = transportKind(channel);
        snapshot.source.address = peer.address.toString();
        snapshot.source.port = peer.port;
        snapshot.receivedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.data = std::move(data);
        // publish releases its lock before signals can call consumer code.
        const core::FrameSnapshotPtr published = m_repository->publish(std::move(snapshot));
        emit frameParsed(published);

        return;
    }
    error.message = QStringLiteral("No parser recognizes this frame");
    emit errorOccurred(error);
}

void ProtocolWorker::startImuAcquisition(const QString &portName, int baudRate, int replyTimeoutMs) {
    const QString port = portName.trimmed();
    if (port.isEmpty() || baudRate <= 0 || replyTimeoutMs <= 0) {
        reportImuError(tr("IMU acquisition requires a port, positive baud rate and positive reply timeout"));
        return;
    }

    stopImuAcquisition();
    m_imuPortName = port;
    m_imuBaudRate = baudRate;
    m_imuReplyTimeoutMs = replyTimeoutMs;

    communication::SerialConfig config;
    config.portName = port;
    config.baudRate = baudRate;
    m_imuSerial->open(config);
}

void ProtocolWorker::stopImuAcquisition() {
    m_imuPoller->stop();
    m_imuSerial->close();
    m_imuRepository->clear();
}

void ProtocolWorker::publishImuFrame(const core::ImuFrame &frame) {
    core::FrameSnapshot snapshot;
    snapshot.protocolId = ImuProtocolId;
    snapshot.source.transport = core::TransportKind::Serial;
    snapshot.source.address = m_imuPortName;
    snapshot.receivedAtUtc = frame.samples.back().receivedAtUtc;
    snapshot.data = std::make_shared<const core::ImuFrame>(frame);
    emit imuFrameReady(m_imuRepository->publish(std::move(snapshot)));
}

void ProtocolWorker::reportImuError(const QString &message, quint8 address) {
    ProtocolError error;
    error.protocolId = ImuProtocolId;
    error.message = message;
    error.imuAddress = address;
    emit imuErrorOccurred(error);
}

} // namespace detail

ProtocolControl::ProtocolControl(QObject *parent, ParserFactory factory,
                                 communication::DecoderFactory decoderFactory)
    : QObject(parent), m_repository(std::make_shared<core::FrameRepository>()),
      m_imuRepository(std::make_shared<core::FrameRepository>()),
      m_worker(new detail::ProtocolWorker(
          factory ? std::move(factory) : ParserFactory(createFrameParsers), m_repository,
          m_imuRepository)) {
    qRegisterMetaType<communication::Channel>("fosd::communication::Channel");
    qRegisterMetaType<communication::Endpoint>("fosd::communication::Endpoint");
    qRegisterMetaType<core::FrameSnapshotPtr>("fosd::core::FrameSnapshotPtr");
    qRegisterMetaType<core::ImuQuaternionSample>("fosd::core::ImuQuaternionSample");
    qRegisterMetaType<ProtocolError>("fosd::protocol::ProtocolError");

    m_worker->moveToThread(&m_thread);

    connect(&m_thread, &QThread::started, m_worker, &detail::ProtocolWorker::initialize);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(this, &ProtocolControl::requestParse, m_worker, &detail::ProtocolWorker::parseFrame,
            Qt::QueuedConnection);

    connect(m_worker, &detail::ProtocolWorker::frameParsed, this, &ProtocolControl::frameParsed);
    connect(m_worker, &detail::ProtocolWorker::errorOccurred, this,
            &ProtocolControl::errorOccurred);
    connect(this, &ProtocolControl::requestStartImuAcquisition, m_worker,
            &detail::ProtocolWorker::startImuAcquisition, Qt::QueuedConnection);
    connect(this, &ProtocolControl::requestStopImuAcquisition, m_worker,
            &detail::ProtocolWorker::stopImuAcquisition, Qt::QueuedConnection);
    connect(m_worker, &detail::ProtocolWorker::imuFrameReady, this, &ProtocolControl::imuFrameReady);
    connect(m_worker, &detail::ProtocolWorker::imuSampleReady, this, &ProtocolControl::imuSampleReady);
    connect(m_worker, &detail::ProtocolWorker::imuStateChanged, this, &ProtocolControl::imuStateChanged);
    connect(m_worker, &detail::ProtocolWorker::imuErrorOccurred, this, &ProtocolControl::imuErrorOccurred);
    // Register parser initialization first, then communication initialization.
    // All started slots complete before the thread processes I/O events.
    m_communication.reset(
        new communication::ConnectControl(m_thread, nullptr, std::move(decoderFactory)));

    connect(m_communication->m_worker.data(), &communication::detail::ConnectWorker::packetReceived,
            m_worker, &detail::ProtocolWorker::parseFrame, Qt::DirectConnection);

    m_thread.start();
}

ProtocolControl::~ProtocolControl() {
    // Stop transports on their thread before stopping parsing and deleting workers.
    QMetaObject::invokeMethod(m_worker, "stopImuAcquisition", Qt::BlockingQueuedConnection);
    m_communication->shutdown();
    m_thread.quit();
    m_thread.wait();
    m_communication.reset();
}

void ProtocolControl::parseFrame(communication::Channel channel, const QByteArray &packet,
                                 const communication::Endpoint &peer) {
    emit requestParse(channel, packet, peer);
}

void ProtocolControl::startImuAcquisition(const QString &portName, int baudRate, int replyTimeoutMs) {
    emit requestStartImuAcquisition(portName, baudRate, replyTimeoutMs);
}

void ProtocolControl::stopImuAcquisition() {
    emit requestStopImuAcquisition();
}
} // namespace protocol
} // namespace fosd
