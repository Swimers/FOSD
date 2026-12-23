#include "protocol/parsers/JCSChannelParser.h"
#include "protocol/parsers/JCSWavelengthParser.h"
#include <QtEndian>
#include <QtTest>
#include <cmath>

using namespace fosd;

namespace {
QByteArray channelPacket(quint16 points, quint8 channel = 1) {
    QByteArray packet(708 + int(points) * 2, '\0');
    packet[0] = packet[2] = char(0xFA);
    packet[1] = packet[3] = char(channel);
    qToLittleEndian<quint16>(points, reinterpret_cast<uchar *>(packet.data() + 6));
    return packet;
}

QByteArray examplePacket() {
    // Protocol document example: CH1=2, CH2=1, N=3.
    return QByteArray::fromHex("fafbfafb020100000000000000000000000000000300000000c0c14400d0c14400b8c144");
}

std::shared_ptr<const core::WavelengthFrame> decode(const QByteArray &packet,
                                                    QString *error = nullptr) {
    return std::dynamic_pointer_cast<const core::WavelengthFrame>(
        protocol::JCSWavelengthParser().parse(packet, error));
}
} // namespace

class JCSParserTests : public QObject {
    Q_OBJECT
private slots:
    void documentExample();
    void sparseChannelsAndUnsignedCounts();
    void emptyAndTrailingBytes();
    void malformedPackets();
    void floatBitPatterns();
    void matchesChannelPacket();
    void validChannelPacketsAreDiscarded();
    void rejectsMalformedChannelPackets();
    void channelPointCountBoundaries();
};

void JCSParserTests::documentExample() {
    QString error = QStringLiteral("stale");
    const auto frame = decode(examplePacket(), &error);
    QVERIFY(frame);
    QVERIFY(error.isEmpty());
    QCOMPARE(frame->recordCount, quint16(3));
    QCOMPARE(frame->records.size(), 3);
    QCOMPARE(frame->version, quint8(0));
    QCOMPARE(frame->dataType, quint8(0));
    QCOMPARE(frame->sequence, quint32(0));
    QCOMPARE(frame->records.at(0).channel, quint8(1));
    QCOMPARE(frame->records.at(0).sensor, quint8(1));
    QCOMPARE(frame->records.at(0).wavelength, 1550.0f);
    QCOMPARE(frame->records.at(1).channel, quint8(1));
    QCOMPARE(frame->records.at(1).sensor, quint8(2));
    QCOMPARE(frame->records.at(1).wavelength, 1550.5f);
    QCOMPARE(frame->records.at(2).channel, quint8(2));
    QCOMPARE(frame->records.at(2).sensor, quint8(1));
    QCOMPARE(frame->records.at(2).wavelength, 1549.75f);
}

void JCSParserTests::sparseChannelsAndUnsignedCounts() {
    QByteArray packet = QByteArray::fromHex("fafbfafb0002000000000000000000000000000103000000");
    packet += examplePacket().mid(24);
    const auto sparse = decode(packet);
    QVERIFY(sparse);
    QCOMPARE(sparse->records.at(0).channel, quint8(2));
    QCOMPARE(sparse->records.at(1).sensor, quint8(2));
    QCOMPARE(sparse->records.at(2).channel, quint8(16));
    QCOMPARE(sparse->records.at(2).sensor, quint8(1));

    packet = QByteArray(24, '\0'); packet.replace(0,4,QByteArray::fromHex("fafbfafb")); packet[19]=char(255); packet[20]=char(255);
    for (int index = 0; index < 255; ++index)
        packet += QByteArray::fromHex("0000c03f");
    const auto maximum = decode(packet);
    QVERIFY(maximum);
    QCOMPARE(maximum->recordCount, quint16(255));
    QCOMPARE(maximum->records.size(), 255);
    QCOMPARE(maximum->records.last().channel, quint8(16));
    QCOMPARE(maximum->records.last().sensor, quint8(255));
    QCOMPARE(maximum->records.last().wavelength, 1.5f);
}

void JCSParserTests::emptyAndTrailingBytes() {
    QByteArray zero(24,'\0'); zero.replace(0,4,QByteArray::fromHex("fafbfafb"));
    const auto empty = decode(zero);
    QVERIFY(empty);
    QCOMPARE(empty->recordCount, quint16(0));
    QVERIFY(empty->records.isEmpty());
    const auto padded = decode(examplePacket() + QByteArray::fromHex("aabbcc"));
    QVERIFY(padded);
    QCOMPARE(padded->records.size(), 3);
    QCOMPARE(padded->records.last().wavelength, 1549.75f);
}

void JCSParserTests::malformedPackets() {
    protocol::JCSWavelengthParser parser;
    const QByteArray valid = examplePacket();
    for (int size = 0; size < valid.size(); ++size) {
        QString error;
        QVERIFY(!parser.parse(valid.left(size), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!parser.parse(valid.left(size))); // Optional error output.
    }
    QVector<QByteArray> invalid;
    QByteArray packet = valid;
    packet[0] = 0;
    invalid.append(packet);
    packet = valid;
    packet[20] = 2; // Total smaller than channel sum.
    invalid.append(packet);
    packet = valid;
    packet[4] = 0; // Total larger than channel sum.
    invalid.append(packet);
    packet = QByteArray::fromHex("fafbfafbffffffffffffffff");
    packet.append(QByteArray(255 * 4, '\0')); // Sum must not wrap at 255.
    invalid.append(packet);
    for (const QByteArray &bytes : invalid) {
        QString error;
        QVERIFY(!parser.parse(bytes, &error));
        QVERIFY(!error.isEmpty());
    }
    QVERIFY(decode(valid)); // Rejection leaves no parser state behind.
}

void JCSParserTests::floatBitPatterns() {
    QByteArray packet = examplePacket().left(24);
    packet += QByteArray::fromHex("0000807f0000c07f000010c0");
    const auto frame = decode(packet);
    QVERIFY(frame);
    QVERIFY(std::isinf(frame->records.at(0).wavelength));
    QVERIFY(std::isnan(frame->records.at(1).wavelength));
    QCOMPARE(frame->records.at(2).wavelength, -2.25f);
}

void JCSParserTests::matchesChannelPacket() {
    protocol::JCSChannelParser parser;
    QCOMPARE(parser.protocolId(), QStringLiteral("jcs.channel"));
    for (int channel = 0; channel < 6; ++channel)
        QVERIFY(parser.matches(channelPacket(3, quint8(channel)).left(4)));
    QVERIFY(!parser.matches(channelPacket(3, 6)));
    QVERIFY(!parser.matches(channelPacket(3, 255)));
    QVERIFY(!parser.matches(QByteArray::fromHex("fafbfafb")));
    QVERIFY(!parser.matches(QByteArray::fromHex("fa01fa")));
}

void JCSParserTests::validChannelPacketsAreDiscarded() {
    protocol::JCSChannelParser parser;
    QByteArray packet = channelPacket(3);
    packet.replace(4, 2, QByteArray::fromHex("abcd"));           // Unknown header bytes.
    packet.replace(8, 6, QByteArray::fromHex("6400c8002c01"));   // X: 100,200,300.
    packet.replace(708, 6, QByteArray::fromHex("0a0014001e00")); // Y: 10,20,30.
    QString error = QStringLiteral("stale");
    QVERIFY(!parser.parse(packet, &error));
    QVERIFY(error.isEmpty()); // Null is intentional, not a decoding error.
    QVERIFY(!parser.parse(packet));
    error = QStringLiteral("stale");
    QVERIFY(!parser.parse(packet + QByteArray::fromHex("aabb"), &error));
    QVERIFY(error.isEmpty());
}

void JCSParserTests::rejectsMalformedChannelPackets() {
    protocol::JCSChannelParser parser;
    const QByteArray valid = channelPacket(3);
    // Includes short headers, incomplete X/padding area, and truncated Y data.
    for (int size = 0; size < valid.size(); ++size) {
        QString error;
        QVERIFY(!parser.parse(valid.left(size), &error));
        QVERIFY(!error.isEmpty());
    }
    QVector<QByteArray> invalid;
    QByteArray packet = valid;
    packet[0] = 0;
    invalid.append(packet);
    packet = valid;
    packet[3] = 2;
    invalid.append(packet);
    invalid.append(channelPacket(3, 6));
    invalid.append(channelPacket(3, 0xFB));
    packet = valid;
    packet[6] = packet[7] = char(0xFF);
    invalid.append(packet);
    for (const QByteArray &bytes : invalid) {
        QString error;
        QVERIFY(!parser.parse(bytes, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!parser.parse(bytes));
    }
}

void JCSParserTests::channelPointCountBoundaries() {
    protocol::JCSChannelParser parser;
    // No MAX_POINTS definition was provided; preserve legacy offset decoding
    // even when the two areas overlap rather than inventing a new restriction.
    const QVector<quint16> counts = {0, 1, 350, 351, 65535};
    for (quint16 count : counts) {
        QString error = QStringLiteral("stale");
        const QByteArray packet = channelPacket(count);
        QVERIFY(!parser.parse(packet, &error));
        QVERIFY(error.isEmpty());
        QVERIFY(!parser.parse(packet.left(packet.size() - 1), &error));
        QVERIFY(!error.isEmpty());
    }
}

QTEST_GUILESS_MAIN(JCSParserTests)
#include "jcs_parser_tests.moc"
