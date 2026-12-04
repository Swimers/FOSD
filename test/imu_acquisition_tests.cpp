#include "ParameterTestIsolation.h"
#include "protocol/ImuPoller.h"
#include "protocol/ModbusRtu.h"
#include "protocol/ProtocolControl.h"
#include <QSignalSpy>
#include <QtTest>

using namespace fosd;
using protocol::detail::ImuPoller;

namespace {

QByteArray quaternionReply(quint8 address) {
    return protocol::modbusRtu::encodeRequest(address, 0x03,
                                              QByteArray::fromHex("084000e00020008000"));
}

} // namespace

class ImuAcquisitionTests : public QObject {
    Q_OBJECT

private slots:
    void wireFormatAndFraming();
    void completeRoundProducesOrderedSamples();
    void invalidRoundIsDroppedAndNextRoundRecovers();
    void failedImuStartDoesNotAffectLegacyFrames();
    void serialLoopbackPublishesSnapshotAndReleasesPort();
};

void ImuAcquisitionTests::wireFormatAndFraming() {
    using namespace protocol::modbusRtu;
    QCOMPARE(readHoldingRegisters(0x50, 0x0051, 4), QByteArray::fromHex("5003005100041859"));
    QCOMPARE(readHoldingRegisters(0x57, 0x0051, 4), QByteArray::fromHex("57030051000419ee"));
    QVERIFY(readHoldingRegisters(0, 0x0051, 4).isEmpty());
    QVERIFY(readHoldingRegisters(0x50, 0xffff, 4).isEmpty());

    const QByteArray good = QByteArray::fromHex("5003084000e00020008000e87a");
    QByteArray badCrc = good;
    badCrc[12] = 0;
    // Ignore bytes unrelated to this poll: CR, a different device, local
    // request echo and a corrupt response. Preserve the partial valid reply.
    QByteArray buffer = "\r" + QByteArray::fromHex("5103084000e00020008000ec86") +
                        readHoldingRegisters(0x50, 0x0051, 4) + badCrc + good.left(7);
    HoldingRegisterReply reply;
    QVERIFY(!takeHoldingRegisterReply(buffer, 0x50, 4, reply));
    QCOMPARE(buffer, good.left(7));

    buffer += good.mid(7) + good;
    QVERIFY(takeHoldingRegisterReply(buffer, 0x50, 4, reply));
    QVERIFY(!reply.exception);
    QCOMPARE(reply.registers, (QVector<quint16>{0x4000, 0xe000, 0x2000, 0x8000}));
    QCOMPARE(buffer, good);

    buffer = QByteArray::fromHex("548302d0e1");
    QVERIFY(takeHoldingRegisterReply(buffer, 0x54, 4, reply));
    QVERIFY(reply.exception);
    QCOMPARE(reply.exceptionCode, quint8(2));
    QVERIFY(buffer.isEmpty());
}

void ImuAcquisitionTests::completeRoundProducesOrderedSamples() {
    ImuPoller poller;
    QVector<quint8> addresses;
    QVector<core::ImuFrame> frames;
    QSignalSpy errors(&poller, &ImuPoller::pollError);
    connect(&poller, &ImuPoller::requestReady, this, [&](const QByteArray &request) {
        const quint8 address = quint8(request.at(0));
        addresses.append(address);
        const QByteArray reply = quaternionReply(address);
        poller.receive(reply.left(4));
        poller.receive(reply.mid(4));
    });
    connect(&poller, &ImuPoller::frameReady, this, [&](const core::ImuFrame &frame) {
        frames.append(frame);
        poller.stop();
    });

    poller.start(9600, 100);
    QTRY_COMPARE(frames.size(), 1);
    QCOMPARE(errors.count(), 0);
    QCOMPARE(addresses.size(), core::ImuCount);
    QCOMPARE(frames[0].sequence, quint64(1));
    for (int i = 0; i < core::ImuCount; ++i) {
        const auto &sample = frames[0].samples[i];
        QCOMPARE(sample.address, quint8(core::ImuFirstAddress + i));
        QCOMPARE(sample.address, addresses[i]);
        QVERIFY(sample.receivedAtUtc.isValid());
        QCOMPARE(sample.receivedAtUtc.timeSpec(), Qt::UTC);
        QCOMPARE(sample.quaternionWxyz[0], 0.5);
        QCOMPARE(sample.quaternionWxyz[1], -0.25);
        QCOMPARE(sample.quaternionWxyz[2], 0.25);
        QCOMPARE(sample.quaternionWxyz[3], -1.0);
    }
    QTest::qWait(30);
    QCOMPARE(addresses.size(), core::ImuCount);
}

void ImuAcquisitionTests::invalidRoundIsDroppedAndNextRoundRecovers() {
    ImuPoller poller;
    int requests = 0;
    int publishedAt = 0;
    QVector<quint8> samples;
    QSignalSpy errors(&poller, &ImuPoller::pollError);
    connect(&poller, &ImuPoller::sampleReady, this,
            [&](const core::ImuQuaternionSample &sample) { samples.append(sample.address); });
    connect(&poller, &ImuPoller::requestReady, this, [&](const QByteArray &request) {
        const quint8 address = quint8(request.at(0));
        ++requests;
        if (requests == 1) {
            poller.receive(QByteArray::fromHex("5003080000000000000000902a"));
        } else if (requests == 5) {
            poller.receive(QByteArray::fromHex("548302d0e1"));
        } else if (requests == 8) {
            // Receive only an unrelated reply while 0x57 is pending. It must
            // time out, and neither this reply nor earlier samples can carry over.
            poller.receive(quaternionReply(0x50));
        } else {
            poller.receive(quaternionReply(address));
        }
    });
    connect(&poller, &ImuPoller::frameReady, this, [&](const core::ImuFrame &frame) {
        publishedAt = requests;
        QCOMPARE(frame.sequence, quint64(1));
        poller.stop();
    });

    poller.start(115200, 35);
    QTRY_COMPARE(publishedAt, 2 * core::ImuCount);
    QCOMPARE(errors.count(), 3);
    QCOMPARE(errors.at(0).at(0).value<quint8>(), quint8(0x50));
    QCOMPARE(errors.at(1).at(0).value<quint8>(), quint8(0x54));
    QCOMPARE(errors.at(2).at(0).value<quint8>(), quint8(0x57));
    QCOMPARE(samples.mid(0, 5), (QVector<quint8>{0x51, 0x52, 0x53, 0x55, 0x56}));
    QCOMPARE(samples.size(), 5 + core::ImuCount);
}

void ImuAcquisitionTests::failedImuStartDoesNotAffectLegacyFrames() {
    ParameterTestIsolation settings;
    settings.reset();
    protocol::ProtocolControl protocol;
    QSignalSpy imuErrors(&protocol, &protocol::ProtocolControl::imuErrorOccurred);
    QSignalSpy imuFrames(&protocol, &protocol::ProtocolControl::imuFrameReady);
    QSignalSpy legacyFrames(&protocol, &protocol::ProtocolControl::frameParsed);
    QSignalSpy legacyErrors(&protocol, &protocol::ProtocolControl::errorOccurred);
    const auto packet = QByteArray::fromHex("5aa5030702007856341201020000c03f10ff000010c0");

    protocol.parseFrame(communication::Channel::Serial, packet);
    QTRY_COMPARE(legacyFrames.count(), 1);
    const auto first = protocol.dataModel()->latest();
    QVERIFY(first);

    protocol.startImuAcquisition(QStringLiteral("FOSD_IMU_TEST_INVALID_PORT"));
    QTRY_VERIFY(imuErrors.count() > 0);
    protocol.stopImuAcquisition();
    protocol.parseFrame(communication::Channel::Serial, packet);
    QTRY_COMPARE(legacyFrames.count(), 2);
    QCOMPARE(legacyErrors.count(), 0);
    QCOMPARE(imuFrames.count(), 0);
    QVERIFY(!protocol.imuDataModel()->latest());
    QCOMPARE(protocol.dataModel()->latest()->revision, first->revision + 1);
}

void ImuAcquisitionTests::serialLoopbackPublishesSnapshotAndReleasesPort() {
    const QString port = qEnvironmentVariable("FOSD_TEST_IMU_PORT");
    const QString peerPort = qEnvironmentVariable("FOSD_TEST_IMU_PEER");
    if (port.isEmpty() || peerPort.isEmpty())
        QSKIP("Set FOSD_TEST_IMU_PORT and FOSD_TEST_IMU_PEER to a dedicated virtual serial pair");

    ParameterTestIsolation settings;
    settings.reset();
    QSerialPort peer(peerPort);
    peer.setBaudRate(9600);
    QVERIFY2(peer.open(QIODevice::ReadWrite), qPrintable(peer.errorString()));

    protocol::ProtocolControl protocol;
    QSignalSpy frames(&protocol, &protocol::ProtocolControl::imuFrameReady);
    QSignalSpy errors(&protocol, &protocol::ProtocolControl::imuErrorOccurred);
    QSignalSpy regularStates(&protocol.communication(), &communication::ConnectControl::stateChanged);
    QSignalSpy regularCommands(&protocol.communication(), &communication::ConnectControl::commandReceived);
    QByteArray requests;
    const auto respond = connect(&peer, &QSerialPort::readyRead, this, [&] {
        requests += peer.readAll();
        while (requests.size() >= 8) {
            const quint8 address = quint8(requests.at(0));
            const QByteArray expected = protocol::modbusRtu::readHoldingRegisters(address, 0x0051, 4);
            QCOMPARE(requests.left(8), expected);
            requests.remove(0, 8);
            const auto reply = quaternionReply(address);
            QCOMPARE(peer.write(reply), qint64(reply.size()));
        }
    });

    protocol.startImuAcquisition(port, 9600, 500);
    QTRY_VERIFY(frames.count() >= 1);
    const auto snapshot = qvariant_cast<core::FrameSnapshotPtr>(frames.front().front());
    QVERIFY(snapshot);
    QCOMPARE(snapshot->source.address, port);
    QCOMPARE(snapshot->protocolId, QStringLiteral("wit-modbus-rtu"));
    const auto frame = std::dynamic_pointer_cast<const core::ImuFrame>(snapshot->data);
    QVERIFY(frame);
    QCOMPARE(frame->samples.front().address, core::ImuFirstAddress);
    QCOMPARE(frame->samples.back().address, core::ImuLastAddress);
    QVERIFY(protocol.imuDataModel()->latest());
    QVERIFY(!protocol.dataModel()->latest());
    QCOMPARE(errors.count(), 0);
    QCOMPARE(regularStates.count(), 0);

    disconnect(respond);
    protocol.stopImuAcquisition();
    QTRY_VERIFY(!protocol.imuDataModel()->latest());
    communication::SerialConfig legacy;
    legacy.portName = port;
    legacy.baudRate = 9600;
    protocol.communication().openSerial(legacy);
    QTRY_VERIFY(!regularStates.isEmpty());
    QCOMPARE(regularStates.last().at(1).value<communication::ConnectionState>(),
             communication::ConnectionState::Connected);
    QCOMPARE(peer.write("legacy\r"), qint64(7));
    QTRY_COMPARE(regularCommands.count(), 1);
    QCOMPARE(regularCommands.front().at(1).toByteArray(), QByteArray("legacy\r"));
}

QTEST_GUILESS_MAIN(ImuAcquisitionTests)
#include "imu_acquisition_tests.moc"
