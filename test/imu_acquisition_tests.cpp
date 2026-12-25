#include "ParameterTestIsolation.h"
#include "config/ParameterStore.h"
#include "protocol/imu/ImuFilter.h"
#include "protocol/imu/ImuPoller.h"
#include "protocol/imu/ModbusRtu.h"
#include "protocol/ProtocolControl.h"
#include <QSignalSpy>
#include <QtMath>
#include <QtTest>
#include <cmath>
#include <limits>

using namespace fosd;
using protocol::detail::ImuPoller;

namespace {

QByteArray quaternionReply(quint8 address) {
    return protocol::modbusRtu::encodeRequest(address, 0x03,
                                              QByteArray::fromHex("084000e00020008000"));
}

core::ImuQuaternionSample rollSample(quint8 address, double rollDegrees, double sign = 1.0) {
    core::ImuQuaternionSample sample;
    sample.address = address;
    const double halfRad = qDegreesToRadians(rollDegrees) * 0.5;
    sample.quaternionWxyz = {{sign * std::cos(halfRad), sign * std::sin(halfRad), 0.0, 0.0}};
    sample.receivedAtUtc = QDateTime::currentDateTimeUtc();
    return sample;
}

double rollDegreesOf(const core::ImuQuaternionSample &sample) {
    const auto &q = sample.quaternionWxyz;
    const double norm = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
    const double w = q[0] / norm, x = q[1] / norm, y = q[2] / norm, z = q[3] / norm;
    return qRadiansToDegrees(std::atan2(2.0 * (w*x + y*z), 1.0 - 2.0 * (x*x + y*y)));
}

} // namespace

class ImuAcquisitionTests : public QObject {
    Q_OBJECT

private slots:
    void wireFormatAndFraming();
    void completeRoundProducesOrderedSamples();
    void invalidRoundIsDroppedAndNextRoundRecovers();
    void imuFilterMovingAverageAndLowPass();
    void imuFilterSettingsPersistAndValidate();
    void failedImuStartDoesNotAffectLegacyFrames();
    void serialLoopbackPublishesSnapshotAndReleasesPort();
};

void ImuAcquisitionTests::wireFormatAndFraming() {
    using namespace protocol::modbusRtu;
    QCOMPARE(readHoldingRegisters(0x50, 0x0051, 4), QByteArray::fromHex("5003005100041859"));
    QCOMPARE(readHoldingRegisters(0x57, 0x0051, 4), QByteArray::fromHex("57030051000419ee"));
    QVERIFY(readHoldingRegisters(0, 0x0051, 4).isEmpty());
    QVERIFY(readHoldingRegisters(0x50, 0xffff, 4).isEmpty());
    QCOMPARE(writeSingleRegister(0x50, 0x001a, 0x0051), QByteArray::fromHex("5006001a00516470"));
    QCOMPARE(writeSingleRegister(0x51, 0x0000, 0x0000), QByteArray::fromHex("510600000000859a"));
    QByteArray writeReply = writeSingleRegister(0x50, 0x001a, 0x0051);
    bool writeException = false;
    quint8 writeExceptionCode = 0;
    QVERIFY(takeWriteRegisterReply(writeReply, 0x50, 0x001a, 0x0051,
                                   writeException, writeExceptionCode));
    QVERIFY(!writeException);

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

void ImuAcquisitionTests::imuFilterMovingAverageAndLowPass() {
    // 1. Moving average reduces alternating jitter and aligns antipodal -q flips.
    protocol::ImuFilterSettings maOnly;
    maOnly.movingAverageEnabled = true;
    maOnly.movingAverageWindow = 4;
    maOnly.lowPassEnabled = false;
    protocol::ImuQuaternionFilter filter(maOnly);

    const std::array<double, 4> jitter{{-10.0, 10.0, -10.0, 10.0}};
    core::ImuQuaternionSample out;
    for (size_t i = 0; i < jitter.size(); ++i) {
        const double sign = (i % 2 == 0) ? 1.0 : -1.0; // Flip q <-> -q every frame
        out = filter.filterSample(rollSample(0x50, jitter[i], sign));
    }
    QVERIFY(std::abs(rollDegreesOf(out)) < 1e-6);

    // Independent channel state: 0x51 is unaffected by 0x50 history.
    const auto otherChannel = filter.filterSample(rollSample(0x51, 25.0));
    QVERIFY(std::abs(rollDegreesOf(otherChannel) - 25.0) < 1e-6);

    // 2. First-order low-pass step response converges monotonically via SLERP.
    protocol::ImuFilterSettings lpOnly;
    lpOnly.movingAverageEnabled = false;
    lpOnly.lowPassEnabled = true;
    lpOnly.lowPassAlpha = 0.25;
    filter.setSettings(lpOnly);

    const auto init = filter.filterSample(rollSample(0x50, 0.0));
    QVERIFY(std::abs(rollDegreesOf(init)) < 1e-6);
    const auto step1 = filter.filterSample(rollSample(0x50, 40.0, -1.0)); // antipodal target
    QVERIFY(std::abs(rollDegreesOf(step1) - 10.0) < 1e-4);
    double prev = rollDegreesOf(step1);
    for (int i = 0; i < 30; ++i) {
        const double current = rollDegreesOf(filter.filterSample(rollSample(0x50, 40.0)));
        QVERIFY(current >= prev - 1e-9);
        QVERIFY(current <= 40.0 + 1e-6);
        prev = current;
    }
    QVERIFY(std::abs(prev - 40.0) < 0.05);

    // 3. Cascaded moving average + low-pass attenuates high-frequency spikes.
    protocol::ImuFilterSettings cascade;
    cascade.movingAverageEnabled = true;
    cascade.movingAverageWindow = 5;
    cascade.lowPassEnabled = true;
    cascade.lowPassAlpha = 0.3;
    filter.setSettings(cascade);

    for (int i = 0; i < 5; ++i)
        filter.filterSample(rollSample(0x50, 0.0));
    const double spikeOut = rollDegreesOf(filter.filterSample(rollSample(0x50, 30.0)));
    QVERIFY(spikeOut > 0.5 && spikeOut < 5.0);

    // 4. Bypass mode passes raw sample through unchanged.
    protocol::ImuFilterSettings bypass;
    bypass.movingAverageEnabled = false;
    bypass.lowPassEnabled = false;
    filter.setSettings(bypass);
    const auto raw = rollSample(0x50, 17.5);
    const auto passthrough = filter.filterSample(raw);
    QCOMPARE(passthrough.quaternionWxyz, raw.quaternionWxyz);
}

void ImuAcquisitionTests::imuFilterSettingsPersistAndValidate() {
    ParameterTestIsolation settings;
    settings.reset();
    {
        protocol::ProtocolControl protocol;
        QSignalSpy available(&protocol, &protocol::ProtocolControl::imuFilterSettingsAvailable);
        QSignalSpy accepted(&protocol, &protocol::ProtocolControl::imuFilterSettingsAccepted);
        QSignalSpy errors(&protocol, &protocol::ProtocolControl::imuFilterSettingsError);
        QTRY_VERIFY(available.count() >= 1);

        protocol::ImuFilterSettings invalid;
        invalid.movingAverageWindow = 0;
        protocol.setImuFilterSettings(invalid);
        QTRY_COMPARE(errors.count(), 1);
        QCOMPARE(accepted.count(), 0);

        invalid.movingAverageWindow = 5;
        invalid.lowPassAlpha = 1.5;
        protocol.setImuFilterSettings(invalid);
        QTRY_COMPARE(errors.count(), 2);

        invalid.lowPassAlpha = std::numeric_limits<double>::quiet_NaN();
        protocol.setImuFilterSettings(invalid);
        QTRY_COMPARE(errors.count(), 3);

        protocol::ImuFilterSettings custom;
        custom.movingAverageEnabled = true;
        custom.movingAverageWindow = 8;
        custom.lowPassEnabled = true;
        custom.lowPassAlpha = 0.2;
        protocol.setImuFilterSettings(custom);
        QTRY_COMPARE(accepted.count(), 1);
        QCOMPARE(accepted.first().first().toBool(), true);
        QCOMPARE(protocol.imuFilterSettings(), custom);

        protocol::ImuFilterSettings persisted;
        QVERIFY(config::ParameterStore().read(&persisted, true));
        QCOMPARE(persisted, custom);
    }

    protocol::ProtocolControl restarted;
    QCOMPARE(restarted.imuFilterSettings().movingAverageWindow, 8);
    QVERIFY(std::abs(restarted.imuFilterSettings().lowPassAlpha - 0.2) < 1e-9);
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
