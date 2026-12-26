#pragma once
#include "protocol/interfaces/IFrameParser.h"
#include "imu/ImuFilter.h"
#include "communication/ConnectControl.h"
#include "core/repositories/FrameRepository.h"
#include "core/models/ImuFrame.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QSerialPort>
#include <array>
#include <functional>

namespace fosd {
namespace communication {
class ConnectControl;
}

namespace protocol {
enum class WavelengthSource { Any, Network, Serial };

struct ProtocolError {
    communication::Channel channel = communication::Channel::Serial;
    communication::Endpoint peer;
    QString protocolId;
    QString message;
    quint8 imuAddress = 0;
};

struct ImuDeviceInfo {
    quint8 address = 0;
    int baudRate = 0;
    bool online = false;
    QString portName;
    QString uniqueId;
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
    void scanImuDevices(const QString &portName, bool fullScan);
    void changeImuAddress(quint8 currentAddress, quint8 newAddress);
    void setImuFilterSettings(const fosd::protocol::ImuFilterSettings &settings);
    void setWavelengthSource(fosd::protocol::WavelengthSource source);
signals:
    void frameParsed(const fosd::core::FrameSnapshotPtr &snapshot);
    void frameIgnored(const fosd::core::FrameSnapshotPtr &snapshot);
    void wavelengthSourceChanged(fosd::protocol::WavelengthSource source);
    void errorOccurred(const fosd::protocol::ProtocolError &error);
    void imuFrameReady(const fosd::core::FrameSnapshotPtr &snapshot);
    void imuSampleReady(const fosd::core::ImuQuaternionSample &sample);
    void imuStateChanged(fosd::communication::ConnectionState state);
    void imuErrorOccurred(const fosd::protocol::ProtocolError &error);
    void imuFilterSettingsAvailable(const fosd::protocol::ImuFilterSettings &settings);
    void imuFilterSettingsAccepted(bool changed);
    void imuFilterSettingsError(const QString &message);
    void imuScanFinished(const QList<fosd::protocol::ImuDeviceInfo> &devices);
    void imuScanError(const QString &message);
    void imuAddressChanged(quint8 oldAddress, quint8 newAddress);
    void imuAddressChangeError(const QString &message);

private:
    void handleImuSample(const core::ImuQuaternionSample &sample);
    void publishImuFrame(const core::ImuFrame &frame);
    void resetImuFilterState();
    void reportImuError(const QString &message, quint8 address = 0);
    bool readRegisters(QSerialPort *port, quint8 address, quint16 firstRegister,
                       quint16 count, QVector<quint16> *registers, QString *error);
    bool writeRegister(QSerialPort *port, quint8 address, quint16 registerAddress,
                       quint16 value, QString *error);

    ParserFactory m_factory;
    FrameParsers m_parsers;
    std::shared_ptr<core::FrameRepository> m_repository;
    std::shared_ptr<core::FrameRepository> m_imuRepository;
    communication::Serialport *m_imuSerial = nullptr;
    ImuPoller *m_imuPoller = nullptr;
    ImuFilterSettings m_imuFilterSettings;
    ImuQuaternionFilter m_imuFilter;
    std::array<core::ImuQuaternionSample, core::ImuCount> m_latestFilteredImuSamples;
    QString m_imuPortName;
    int m_imuBaudRate = 0;
    int m_imuReplyTimeoutMs = 0;
    WavelengthSource m_wavelengthSource = WavelengthSource::Any;
    QSerialPort *m_configSerial = nullptr;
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
    void scanImuDevices(const QString &portName, bool fullScan = false);
    void changeImuAddress(quint8 currentAddress, quint8 newAddress);
    void setImuFilterSettings(const ImuFilterSettings &settings);
    ImuFilterSettings imuFilterSettings() const {
        return m_imuFilterSettings;
    }
    void setWavelengthSource(WavelengthSource source);
    WavelengthSource wavelengthSource() const {
        return m_wavelengthSource;
    }
signals:
    void frameParsed(const fosd::core::FrameSnapshotPtr &snapshot);
    void frameIgnored(const fosd::core::FrameSnapshotPtr &snapshot);
    void wavelengthSourceChanged(fosd::protocol::WavelengthSource source);
    void errorOccurred(const fosd::protocol::ProtocolError &error);
    void imuFrameReady(const fosd::core::FrameSnapshotPtr &snapshot);
    void imuSampleReady(const fosd::core::ImuQuaternionSample &sample);
    void imuStateChanged(fosd::communication::ConnectionState state);
    void imuErrorOccurred(const fosd::protocol::ProtocolError &error);
    void imuFilterSettingsAvailable(const fosd::protocol::ImuFilterSettings &settings);
    void imuFilterSettingsAccepted(bool changed);
    void imuFilterSettingsError(const QString &message);
    void imuScanFinished(const QList<fosd::protocol::ImuDeviceInfo> &devices);
    void imuScanError(const QString &message);
    void imuAddressChanged(quint8 oldAddress, quint8 newAddress);
    void imuAddressChangeError(const QString &message);
    void requestParse(fosd::communication::Channel channel, const QByteArray &packet,
                      const fosd::communication::Endpoint &peer);

private:
    Q_SIGNAL void requestStartImuAcquisition(const QString &portName, int baudRate, int replyTimeoutMs);
    Q_SIGNAL void requestStopImuAcquisition();
    Q_SIGNAL void requestScanImuDevices(const QString &portName, bool fullScan);
    Q_SIGNAL void requestChangeImuAddress(quint8 currentAddress, quint8 newAddress);
    Q_SIGNAL void requestSetImuFilterSettings(const fosd::protocol::ImuFilterSettings &settings);
    Q_SIGNAL void requestSetWavelengthSource(fosd::protocol::WavelengthSource source);

    std::shared_ptr<core::FrameRepository> m_repository;
    std::shared_ptr<core::FrameRepository> m_imuRepository;
    ImuFilterSettings m_imuFilterSettings;
    WavelengthSource m_wavelengthSource = WavelengthSource::Any;
    QThread m_thread;
    detail::ProtocolWorker *m_worker = nullptr;

    std::unique_ptr<communication::ConnectControl> m_communication;
};

} // namespace protocol
} // namespace fosd
Q_DECLARE_METATYPE(fosd::protocol::ProtocolError);
Q_DECLARE_METATYPE(fosd::protocol::ImuDeviceInfo);
Q_DECLARE_METATYPE(QList<fosd::protocol::ImuDeviceInfo>);
Q_DECLARE_METATYPE(fosd::protocol::ImuFilterSettings);
Q_DECLARE_METATYPE(fosd::protocol::WavelengthSource);
