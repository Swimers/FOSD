#include "calculation/CalculationControl.h"
#include "core/models/DeformationResultAccessor.h"
#include "communication/decoders/PacketDecoders.h"
#include "protocol/ProtocolControl.h"
#include "protocol/parsers/SerialWavelengthParser.h"
#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace fosd;

namespace {

std::shared_ptr<const core::WavelengthFrame> decodeSerial(const QByteArray &packet,
                                                          QString *error = nullptr) {
    return std::dynamic_pointer_cast<const core::WavelengthFrame>(
        protocol::SerialWavelengthParser().parse(packet, error));
}

} // namespace

class SerialWavelengthParserTests : public QObject {
    Q_OBJECT
private slots:
    void parsesSingleAndMultiChannelZeroBasedToOneBased();
    void rejectsMalformedPayloads();
    void endToEndSerialCycleToWing3FbgCalculation();
};

void SerialWavelengthParserTests::parsesSingleAndMultiChannelZeroBasedToOneBased() {
    protocol::SerialWavelengthParser parser;
    QCOMPARE(parser.protocolId(), QStringLiteral("serial.wavelength"));

    const QByteArray packet =
        "CH0_S0=1541.140015\n"
        "CH0_S1=1544.299927\n"
        "CH0_S2=1546.628906\n"
        "CH0_S3=1549.859985\n"
        "CH0_S4=1552.175415\n"
        "CH1_S0=1555.000000";

    QVERIFY(parser.matches(packet));
    QString error = QStringLiteral("stale");
    const auto frame = decodeSerial(packet, &error);
    QVERIFY(frame);
    QVERIFY(error.isEmpty());
    QCOMPARE(frame->recordCount, quint16(6));
    QCOMPARE(frame->records.size(), 6);

    QCOMPARE(frame->records[0].channel, quint8(1));
    QCOMPARE(frame->records[0].sensor, quint8(1));
    QCOMPARE(frame->records[0].wavelength, 1541.140015f);

    QCOMPARE(frame->records[4].channel, quint8(1));
    QCOMPARE(frame->records[4].sensor, quint8(5));
    QCOMPARE(frame->records[4].wavelength, 1552.175415f);

    QCOMPARE(frame->records[5].channel, quint8(2));
    QCOMPARE(frame->records[5].sensor, quint8(1));
    QCOMPARE(frame->records[5].wavelength, 1555.0f);
}

void SerialWavelengthParserTests::rejectsMalformedPayloads() {
    protocol::SerialWavelengthParser parser;
    QVERIFY(!parser.matches("SET 1"));
    QVERIFY(!parser.matches(QByteArray::fromHex("5aa50101000000000000")));

    const QVector<QByteArray> invalid{
        "",
        "CH0_S0=0.0",
        "CH0_S0=-1550.0",
        "CH0_S0=nan",
        "CH0_S0=inf",
        "CH0_S0=abc",
        "CH255_S0=1550.0",
        "CH0_S255=1550.0",
        "CH0_S0=1550.0\nCH0_S0=1551.0",
        "CH0_S0=1550.0CH0_S1=1551.0",
    };
    for (const QByteArray &bad : invalid) {
        QString error;
        QVERIFY(!parser.parse(bad, &error));
        QVERIFY(!error.isEmpty());
    }
}

void SerialWavelengthParserTests::endToEndSerialCycleToWing3FbgCalculation() {
    protocol::ProtocolControl protocol;
    Calculation::CalculationControl calculation(protocol.dataModel());
    QSignalSpy frames(&protocol, &protocol::ProtocolControl::frameParsed);
    QSignalSpy ignoredFrames(&protocol, &protocol::ProtocolControl::frameIgnored);
    QSignalSpy configured(&calculation, &Calculation::CalculationControl::configurationAccepted);
    QSignalSpy models(&calculation, &Calculation::CalculationControl::modelAccepted);
    QSignalSpy results(&calculation, &Calculation::CalculationControl::resultReady);
    QSignalSpy calcErrors(&calculation, &Calculation::CalculationControl::errorOccurred);

    // Select Serial as active wavelength data source; UDP/TCP packets must be ignored.
    protocol.setWavelengthSource(protocol::WavelengthSource::Serial);
    QCOMPARE(protocol.wavelengthSource(), protocol::WavelengthSource::Serial);

    // 5 sensors on CH0 (mapped to CH1_1..5); Wing3FbgIFE selects 3 of them (indices 1, 2, 3).
    Calculation::CalculationConfiguration cfg;
    cfg.strainCalibration.originalWavelength = {1541.0, 1544.0, 1547.0, 1550.0, 1553.0};
    cfg.strainCalibration.calibrationFactor = 0.00075;
    cfg.strainCalibration.A = 1.0;
    cfg.strainCalibration.B = 0.0;
    cfg.channelCalibration.channelIndices = {1, 2, 3};
    cfg.channelCalibration.calibrationFactors = {1.0, 1.0, 1.0};

    const auto wingMesh = core::MeshGeometry::fromPoints({
        {1, {0.0, 0.0, 0.0}},
        {2, {800.0, 0.0, 0.0}},
        {3, {1600.0, 0.0, 0.0}},
    });
    calculation.selectReconstructionMethod(Calculation::ReconstructionMethod::Wing3FbgIfe);
    calculation.setConfiguration(cfg);
    calculation.setModel(wingMesh);
    QTRY_COMPARE(configured.count(), 1);
    QTRY_COMPARE(models.count(), 1);

    communication::SerialPacketDecoder decoder;
    QSignalSpy decoderErrors(&decoder, &communication::IPacketDecoder::errorOccurred);
    QVERIFY(decoder.initialize());

    auto makeSerialStream = [&](double tipMm) {
        const double L = 1.6;
        const double tipM = tipMm / 1000.0;
        const std::array<double, 3> stationsM{{0.48, 0.80, 1.12}};
        QByteArray out;
        for (int s = 0; s < 5; ++s) {
            double wl = cfg.strainCalibration.originalWavelength[size_t(s)];
            if (s >= 1 && s <= 3 && tipMm != 0.0) {
                const double u = stationsM[size_t(s - 1)] / L;
                const double curvature = (3.0 * tipM / (L * L)) * (1.0 - u);
                const double strain = 0.032 * curvature;
                wl += strain / cfg.strainCalibration.calibrationFactor;
            }
            out += QString("CH0_S%1=%2\n").arg(s).arg(wl, 0, 'f', 6).toLatin1();
        }
        return out;
    };

    // Feed initial partial + 2 baseline cycles + 1 loaded cycle (tip = 50 mm) + trigger next cycle.
    const QByteArray stream =
        "CH0_S3=1550.000000\nCH0_S4=1553.000000\n" +
        makeSerialStream(0.0) +
        makeSerialStream(0.0) +
        makeSerialStream(50.0) +
        "CH0_S0=1541.000000\n";

    const auto packets = decoder.feed(stream, communication::Endpoint());
    QCOMPARE(decoderErrors.count(), 0);
    QCOMPARE(packets.size(), 2);

    for (int i = 0; i < packets.size(); ++i) {
        const int beforeFrames = frames.count();
        const int beforeResults = results.count();
        protocol.parseFrame(communication::Channel::Serial, packets[i], communication::Endpoint());
        QTRY_COMPARE(frames.count(), beforeFrames + 1);
        QTRY_COMPARE(results.count(), beforeResults + 1);
    }
    const auto latest = calculation.dataModel()->latest();
    QVERIFY(latest);
    QCOMPARE(latest->algorithmId, QStringLiteral("FBG.Wing3"));
    std::array<double, 3> root{}, middle{}, tip{};
    QVERIFY(core::DeformationResultAccessor::displacementById(*latest, 1, root));
    QVERIFY(core::DeformationResultAccessor::displacementById(*latest, 2, middle));
    QVERIFY(core::DeformationResultAccessor::displacementById(*latest, 3, tip));
    QCOMPARE(root[2], 0.0);
    QVERIFY(std::abs(middle[2] - 15.625) < 0.02);
    QVERIFY(std::abs(tip[2] - 50.0) < 0.02);
    QCOMPARE(calcErrors.count(), 0);

    // A UDP packet arriving while Serial source is active must be ignored by downstream pipeline.
    QByteArray mpPacket(10 + 3 * 6, '\0');
    mpPacket[0] = char(0x5a);
    mpPacket[1] = char(0xa5);
    mpPacket[2] = 1;
    mpPacket[3] = 1;
    mpPacket[4] = 3;
    protocol.parseFrame(communication::Channel::Udp, mpPacket, communication::Endpoint());
    QTRY_COMPARE(ignoredFrames.count(), 1);
    QCOMPARE(frames.count(), 2);
    QCOMPARE(protocol.dataModel()->latest(), latest->sourceFrame);

    // Switching back to Network source ignores Serial packets.
    protocol.setWavelengthSource(protocol::WavelengthSource::Network);
    QCOMPARE(protocol.wavelengthSource(), protocol::WavelengthSource::Network);
    protocol.parseFrame(communication::Channel::Serial, packets.first(), communication::Endpoint());
    QTRY_COMPARE(ignoredFrames.count(), 2);
    QCOMPARE(frames.count(), 2);
}

QTEST_GUILESS_MAIN(SerialWavelengthParserTests)
#include "serial_wavelength_parser_tests.moc"
