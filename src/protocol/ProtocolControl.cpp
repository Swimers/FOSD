#include "ProtocolControl.h"
#include "imu/ImuPoller.h"
#include "imu/ModbusRtu.h"
#include "communication/ConnectControl.h"
#include "communication/transports/Serialport.h"
#include "config/ParameterStore.h"
#include <QDateTime>
#include <QElapsedTimer>
#include <QSerialPort>
#include <QSerialPortInfo>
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

    QString filterError;
    if (config::ParameterStore().initialize(&m_imuFilterSettings, &filterError)) {
        m_imuFilter.setSettings(m_imuFilterSettings);
        emit imuFilterSettingsAvailable(m_imuFilterSettings);
    } else {
        m_imuFilter.setSettings(m_imuFilterSettings);
        emit imuFilterSettingsAvailable(m_imuFilterSettings);
        if (!filterError.isEmpty())
            emit imuFilterSettingsError(filterError);
    }

    m_imuSerial = new communication::Serialport(this);
    m_imuPoller = new ImuPoller(this);
    m_configSerial = new QSerialPort(this);
    connect(m_imuSerial, &communication::Serialport::bytesReceived, m_imuPoller, &ImuPoller::receive);
    connect(m_imuSerial, &communication::Serialport::stateChanged, this,
            [this](communication::ConnectionState state) {
                if (state == communication::ConnectionState::Connected) {
                    resetImuFilterState();
                    m_imuPoller->start(m_imuBaudRate, m_imuReplyTimeoutMs);
                } else if (state == communication::ConnectionState::Closed) {
                    m_imuPoller->stop();
                    resetImuFilterState();
                    m_imuRepository->clear();
                }
                emit imuStateChanged(state);
            });
    connect(m_imuSerial, &communication::Serialport::errorOccurred, this,
            [this](const communication::CommunicationError &error) { reportImuError(error.message); });
    connect(m_imuPoller, &ImuPoller::requestReady, this,
            [this](const QByteArray &request) { m_imuSerial->send(request); });
    connect(m_imuPoller, &ImuPoller::frameReady, this, &ProtocolWorker::publishImuFrame);
    connect(m_imuPoller, &ImuPoller::sampleReady, this, &ProtocolWorker::handleImuSample);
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

        const bool sourceMatches =
            (m_wavelengthSource == WavelengthSource::Any)
                ? true
                : (m_wavelengthSource == WavelengthSource::Serial)
                      ? (channel == communication::Channel::Serial)
                      : (channel == communication::Channel::Udp ||
                         channel == communication::Channel::Tcp);
        if (!sourceMatches) {
            emit frameIgnored(std::make_shared<const core::FrameSnapshot>(std::move(snapshot)));
            return;
        }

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
    resetImuFilterState();
    m_imuRepository->clear();
}

bool ProtocolWorker::readRegisters(QSerialPort *port, quint8 address, quint16 firstRegister,
                                   quint16 count, QVector<quint16> *registers, QString *error) {
    port->clear(QSerialPort::AllDirections);
    const QByteArray request = modbusRtu::readHoldingRegisters(address, firstRegister, count);
    if (request.isEmpty() || port->write(request) != request.size() || !port->waitForBytesWritten(100)) {
        if (error) *error = tr("发送读寄存器请求失败");
        return false;
    }
    QByteArray buffer;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 150) {
        if (port->bytesAvailable() == 0 && !port->waitForReadyRead(20))
            continue;
        buffer += port->readAll();
        modbusRtu::HoldingRegisterReply reply;
        if (!modbusRtu::takeHoldingRegisterReply(buffer, address, count, reply))
            continue;
        if (reply.exception) {
            if (error) *error = tr("Modbus 异常 0x%1").arg(reply.exceptionCode, 2, 16, QLatin1Char('0'));
            return false;
        }
        if (registers) *registers = reply.registers;
        return true;
    }
    if (error) *error = tr("读取寄存器超时");
    return false;
}

bool ProtocolWorker::writeRegister(QSerialPort *port, quint8 address, quint16 registerAddress,
                                   quint16 value, QString *error) {
    port->clear(QSerialPort::AllDirections);
    const QByteArray request = modbusRtu::writeSingleRegister(address, registerAddress, value);
    if (request.isEmpty() || port->write(request) != request.size() || !port->waitForBytesWritten(100)) {
        if (error) *error = tr("发送写寄存器请求失败");
        return false;
    }
    QByteArray buffer;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 200) {
        if (port->bytesAvailable() == 0 && !port->waitForReadyRead(20))
            continue;
        buffer += port->readAll();
        bool exception = false;
        quint8 exceptionCode = 0;
        if (!modbusRtu::takeWriteRegisterReply(buffer, address, registerAddress, value,
                                               exception, exceptionCode))
            continue;
        if (exception) {
            if (error) *error = tr("Modbus 写入异常 0x%1").arg(exceptionCode, 2, 16, QLatin1Char('0'));
            return false;
        }
        return true;
    }
    if (error) *error = tr("写寄存器超时");
    return false;
}

void ProtocolWorker::scanImuDevices(const QString &portName, bool fullScan) {
    m_imuPoller->stop();
    m_imuSerial->close();
    const QString selectedPort = portName.trimmed();
    if (selectedPort.isEmpty() && !fullScan) {
        emit imuScanError(tr("请选择 IMU 串口"));
        return;
    }
    QStringList ports;
    if (fullScan) {
        for (const auto &info : QSerialPortInfo::availablePorts())
            ports.append(info.portName());
    } else {
        ports.append(selectedPort);
    }
    const QList<int> bauds = fullScan ? QList<int>{4800, 9600, 19200, 38400, 57600, 115200, 230400}
                                     : QList<int>{115200, 9600};
    const int firstAddress = fullScan ? 1 : core::ImuFirstAddress;
    const int lastAddress = fullScan ? 0x7f : core::ImuLastAddress;
    QList<ImuDeviceInfo> devices;
    bool openedAny = false;
    for (const QString &portNameEntry : ports) {
        m_imuPortName = portNameEntry;
        for (const int baud : bauds) {
            if (m_configSerial->isOpen()) m_configSerial->close();
            m_configSerial->setPortName(m_imuPortName);
            m_configSerial->setBaudRate(baud);
            m_configSerial->setDataBits(QSerialPort::Data8);
            m_configSerial->setParity(QSerialPort::NoParity);
            m_configSerial->setStopBits(QSerialPort::OneStop);
            if (!m_configSerial->open(QIODevice::ReadWrite))
                continue;
            openedAny = true;
            for (int address = firstAddress; address <= lastAddress; ++address) {
            QVector<quint16> addressReply;
            QString error;
            if (!readRegisters(m_configSerial, quint8(address), 0x001a, 1, &addressReply, &error))
                continue;
            ImuDeviceInfo info;
            info.address = quint8(address);
            info.baudRate = baud;
            info.online = true;
            info.portName = m_imuPortName;
            QVector<quint16> idReply;
            if (readRegisters(m_configSerial, quint8(address), 0x007f, 6, &idReply, nullptr)) {
                for (const quint16 value : idReply)
                    info.uniqueId += QStringLiteral("%1").arg(value, 4, 16, QLatin1Char('0'));
            }
            bool duplicate = false;
            for (const auto &known : devices)
                duplicate = duplicate || (known.address == info.address &&
                                          known.portName == info.portName);
            if (!duplicate) {
                const bool firstDevice = devices.isEmpty();
                devices.append(info);
                if (firstDevice)
                    m_imuBaudRate = baud;
            }
            }
        }
    }
    m_configSerial->close();
    if (!openedAny) {
        emit imuScanError(tr("无法打开 IMU 串口"));
        return;
    }
    emit imuScanFinished(devices);
}

void ProtocolWorker::changeImuAddress(quint8 currentAddress, quint8 newAddress) {
    if (currentAddress < 1 || currentAddress > 0x7f || newAddress < 1 || newAddress > 0x7f ||
        currentAddress == newAddress) {
        emit imuAddressChangeError(tr("IMU 地址必须为 0x01–0x7F 且新旧地址不同"));
        return;
    }
    m_imuPoller->stop();
    m_imuSerial->close();
    if (m_imuPortName.isEmpty() || m_imuBaudRate <= 0) {
        emit imuAddressChangeError(tr("请先扫描或连接 IMU 串口"));
        return;
    }
    if (m_configSerial->isOpen()) m_configSerial->close();
    m_configSerial->setPortName(m_imuPortName);
    m_configSerial->setBaudRate(m_imuBaudRate);
    m_configSerial->setDataBits(QSerialPort::Data8);
    m_configSerial->setParity(QSerialPort::NoParity);
    m_configSerial->setStopBits(QSerialPort::OneStop);
    if (!m_configSerial->open(QIODevice::ReadWrite)) {
        emit imuAddressChangeError(m_configSerial->errorString());
        return;
    }
    QString error;
    const bool ok = writeRegister(m_configSerial, currentAddress, 0x0069, 0xb588, &error) &&
                    writeRegister(m_configSerial, currentAddress, 0x001a, newAddress, &error) &&
                    writeRegister(m_configSerial, newAddress, 0x0000, 0x0000, &error);
    QVector<quint16> readback;
    const bool verified = ok && readRegisters(m_configSerial, newAddress, 0x001a, 1, &readback, &error) &&
                          !readback.isEmpty() && readback.first() == newAddress;
    m_configSerial->close();
    if (!verified) {
        if (error.isEmpty())
            error = tr("新地址读回校验失败");
        emit imuAddressChangeError(error);
        return;
    }
    emit imuAddressChanged(currentAddress, newAddress);
}

void ProtocolWorker::setImuFilterSettings(const ImuFilterSettings &settings) {
    QString error;
    if (!config::ParameterStore().write(settings, true, &error)) {
        emit imuFilterSettingsError(error);
        return;
    }
    const bool changed = settings != m_imuFilterSettings;
    if (changed) {
        m_imuFilterSettings = settings;
        m_imuFilter.setSettings(settings);
        m_latestFilteredImuSamples = {};
    }
    emit imuFilterSettingsAvailable(m_imuFilterSettings);
    emit imuFilterSettingsAccepted(changed);
}

void ProtocolWorker::setWavelengthSource(WavelengthSource source) {
    if (m_wavelengthSource == source)
        return;
    m_wavelengthSource = source;
    m_repository->clear();
    emit wavelengthSourceChanged(source);
}

void ProtocolWorker::handleImuSample(const core::ImuQuaternionSample &sample) {
    const core::ImuQuaternionSample filtered = m_imuFilter.filterSample(sample);
    if (filtered.address >= core::ImuFirstAddress && filtered.address <= core::ImuLastAddress)
        m_latestFilteredImuSamples[size_t(filtered.address - core::ImuFirstAddress)] = filtered;
    emit imuSampleReady(filtered);
}

void ProtocolWorker::resetImuFilterState() {
    m_imuFilter.reset();
    m_latestFilteredImuSamples = {};
}

void ProtocolWorker::publishImuFrame(const core::ImuFrame &frame) {
    core::ImuFrame filtered = frame;
    for (size_t i = 0; i < filtered.samples.size(); ++i) {
        const auto &rawSample = frame.samples[i];
        const auto &cached = m_latestFilteredImuSamples[i];
        if (cached.address == rawSample.address &&
            cached.receivedAtUtc == rawSample.receivedAtUtc) {
            filtered.samples[i] = cached;
        } else {
            filtered.samples[i] = m_imuFilter.filterSample(rawSample);
        }
    }
    core::FrameSnapshot snapshot;
    snapshot.protocolId = ImuProtocolId;
    snapshot.source.transport = core::TransportKind::Serial;
    snapshot.source.address = m_imuPortName;
    snapshot.receivedAtUtc = filtered.samples.back().receivedAtUtc;
    snapshot.data = std::make_shared<const core::ImuFrame>(filtered);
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
    qRegisterMetaType<ImuDeviceInfo>("fosd::protocol::ImuDeviceInfo");
    qRegisterMetaType<QList<ImuDeviceInfo>>("QList<fosd::protocol::ImuDeviceInfo>");
    qRegisterMetaType<ImuFilterSettings>("fosd::protocol::ImuFilterSettings");
    qRegisterMetaType<WavelengthSource>("fosd::protocol::WavelengthSource");

    config::ParameterStore().read(&m_imuFilterSettings, false);

    m_worker->moveToThread(&m_thread);

    connect(&m_thread, &QThread::started, m_worker, &detail::ProtocolWorker::initialize);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(this, &ProtocolControl::requestParse, m_worker, &detail::ProtocolWorker::parseFrame,
            Qt::QueuedConnection);

    connect(m_worker, &detail::ProtocolWorker::frameParsed, this, &ProtocolControl::frameParsed);
    connect(m_worker, &detail::ProtocolWorker::frameIgnored, this, &ProtocolControl::frameIgnored);
    connect(this, &ProtocolControl::requestSetWavelengthSource, m_worker,
            &detail::ProtocolWorker::setWavelengthSource, Qt::QueuedConnection);
    connect(m_worker, &detail::ProtocolWorker::wavelengthSourceChanged, this,
            &ProtocolControl::wavelengthSourceChanged);
    connect(m_worker, &detail::ProtocolWorker::errorOccurred, this,
            &ProtocolControl::errorOccurred);
    connect(this, &ProtocolControl::requestStartImuAcquisition, m_worker,
            &detail::ProtocolWorker::startImuAcquisition, Qt::QueuedConnection);
    connect(this, &ProtocolControl::requestStopImuAcquisition, m_worker,
            &detail::ProtocolWorker::stopImuAcquisition, Qt::QueuedConnection);
    connect(this, &ProtocolControl::requestScanImuDevices, m_worker,
            &detail::ProtocolWorker::scanImuDevices, Qt::QueuedConnection);
    connect(this, &ProtocolControl::requestChangeImuAddress, m_worker,
            &detail::ProtocolWorker::changeImuAddress, Qt::QueuedConnection);
    connect(this, &ProtocolControl::requestSetImuFilterSettings, m_worker,
            &detail::ProtocolWorker::setImuFilterSettings, Qt::QueuedConnection);
    connect(m_worker, &detail::ProtocolWorker::imuFrameReady, this, &ProtocolControl::imuFrameReady);
    connect(m_worker, &detail::ProtocolWorker::imuSampleReady, this, &ProtocolControl::imuSampleReady);
    connect(m_worker, &detail::ProtocolWorker::imuStateChanged, this, &ProtocolControl::imuStateChanged);
    connect(m_worker, &detail::ProtocolWorker::imuErrorOccurred, this, &ProtocolControl::imuErrorOccurred);
    connect(m_worker, &detail::ProtocolWorker::imuFilterSettingsAvailable, this,
            [this](const ImuFilterSettings &settings) {
                m_imuFilterSettings = settings;
                emit imuFilterSettingsAvailable(settings);
            });
    connect(m_worker, &detail::ProtocolWorker::imuFilterSettingsAccepted, this,
            &ProtocolControl::imuFilterSettingsAccepted);
    connect(m_worker, &detail::ProtocolWorker::imuFilterSettingsError, this,
            &ProtocolControl::imuFilterSettingsError);
    connect(m_worker, &detail::ProtocolWorker::imuScanFinished, this,
            &ProtocolControl::imuScanFinished);
    connect(m_worker, &detail::ProtocolWorker::imuScanError, this,
            &ProtocolControl::imuScanError);
    connect(m_worker, &detail::ProtocolWorker::imuAddressChanged, this,
            &ProtocolControl::imuAddressChanged);
    connect(m_worker, &detail::ProtocolWorker::imuAddressChangeError, this,
            &ProtocolControl::imuAddressChangeError);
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

void ProtocolControl::scanImuDevices(const QString &portName, bool fullScan) {
    emit requestScanImuDevices(portName, fullScan);
}

void ProtocolControl::changeImuAddress(quint8 currentAddress, quint8 newAddress) {
    emit requestChangeImuAddress(currentAddress, newAddress);
}

void ProtocolControl::setImuFilterSettings(const ImuFilterSettings &settings) {
    emit requestSetImuFilterSettings(settings);
}

void ProtocolControl::setWavelengthSource(WavelengthSource source) {
    if (m_wavelengthSource == source)
        return;
    m_wavelengthSource = source;
    emit requestSetWavelengthSource(source);
}
} // namespace protocol
} // namespace fosd
