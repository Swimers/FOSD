#include "communication/decoders/PacketDecoders.h"

#include <QtEndian>
#include <QtTest>

using namespace fosd::communication;

namespace {
int customFrameSize(const QByteArray &bytes) {
    return bytes.size() < 3 ? 0 : int(uchar(bytes.at(2)));
}

bool customFrameValid(const QByteArray &bytes) {
    return bytes.endsWith('!');
}

int incompleteFrameSize(const QByteArray &) {
    return 0;
}

QByteArray frame(quint16 count = 1) {
    QByteArray bytes(10 + count * 6, '\0');
    bytes[0] = char(0x5a);
    bytes[1] = char(0xa5);
    bytes[2] = 1;
    qToLittleEndian<quint16>(count, reinterpret_cast<uchar *>(bytes.data() + 4));
    return bytes;
}
} // namespace

class PacketDecoderTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void udpValidation();
    void tcpEverySplit();
    void tcpNoiseAndReset();
    void customRulesAndRecovery();
    void serialCommands();
    void serialLimitAndReset();
    void serialCustomTerminator();
    void serialProtocolFrames();
    void serialRulesAndFallback();
    void invalidConfiguration();
    void decoderErrorSignals();
    void jcsChannelPackets();
    void serialWavelengthCycles();
};

void PacketDecoderTests::initTestCase() {
    qRegisterMetaType<DecoderError>("fosd::communication::DecoderError");
}

void PacketDecoderTests::udpValidation() {
    UdpPacketDecoder decoder;
    const QByteArray packet = frame();
    QCOMPARE(decoder.feed(packet, Endpoint()), QVector<QByteArray>({packet}));
    QVERIFY(decoder.feed({}, Endpoint()).isEmpty());
    QVERIFY(decoder.feed(packet.left(9), Endpoint()).isEmpty());
    QVERIFY(decoder.feed(packet.left(packet.size() - 1), Endpoint()).isEmpty());
    QVERIFY(decoder.feed(packet + 'x', Endpoint()).isEmpty());
    QVERIFY(decoder.feed(packet + packet, Endpoint()).isEmpty());
    QByteArray bad = packet;
    bad[0] = char(0xa5);
    bad[1] = char(0x5a);
    QVERIFY(decoder.feed(bad, Endpoint()).isEmpty());
    // Separate datagrams are never joined.
    QVERIFY(decoder.feed(packet.left(8), Endpoint()).isEmpty());
    QVERIFY(decoder.feed(packet.mid(8), Endpoint()).isEmpty());
    QCOMPARE(decoder.feed(frame(0), Endpoint()), QVector<QByteArray>({frame(0)}));
}

void PacketDecoderTests::tcpEverySplit() {
    const QByteArray a = frame(2), b = frame(0);
    const QByteArray stream = a + b;
    for (int split = 0; split <= stream.size(); ++split) {
        TcpPacketDecoder decoder;
        QVector<QByteArray> packets = decoder.feed(stream.left(split), Endpoint());
        packets += decoder.feed(stream.mid(split), Endpoint());
        QCOMPARE(packets, QVector<QByteArray>({a, b}));
    }
    TcpPacketDecoder decoder;
    QVector<QByteArray> packets;
    for (char byte : stream)
        packets += decoder.feed(QByteArray(1, byte), Endpoint());
    QCOMPARE(packets, QVector<QByteArray>({a, b}));
}

void PacketDecoderTests::tcpNoiseAndReset() {
    TcpPacketDecoder decoder;
    QByteArray packet = frame(2);
    packet.replace(12, 2, QByteArray::fromHex("5aa5"));
    QVERIFY(decoder.feed(QByteArray("noise") + packet.left(1), Endpoint()).isEmpty());
    QCOMPARE(decoder.feed(packet.mid(1) + "junk" + frame(0), Endpoint()),
             QVector<QByteArray>({packet, frame(0)}));
    QVERIFY(decoder.feed(frame().left(8), Endpoint()).isEmpty());
    decoder.reset();
    QVERIFY(decoder.feed(frame().mid(8), Endpoint()).isEmpty());
    QCOMPARE(decoder.feed(frame(), Endpoint()), QVector<QByteArray>({frame()}));
}

void PacketDecoderTests::customRulesAndRecovery() {
    PacketRule rule;
    rule.marker = "XY";
    rule.maxFrameSize = 8;
    rule.frameSize = customFrameSize;
    rule.validate = customFrameValid;
    const QByteArray valid = QByteArray("XY") + char(4) + '!';
    UdpPacketDecoder udp({rule});
    QCOMPARE(udp.feed(valid, Endpoint()), QVector<QByteArray>({valid}));
    QVERIFY(udp.feed(QByteArray("XY") + char(4) + '?', Endpoint()).isEmpty());
    TcpPacketDecoder tcp({rule, Rule::MP_PacketRule()});
    const QByteArray invalid = QByteArray("XY") + char(9) + "XY" + char(4) + '?';
    QCOMPARE(tcp.feed(invalid + valid + frame(), Endpoint()),
             QVector<QByteArray>({valid, frame()}));
    rule.frameSize = incompleteFrameSize;
    TcpPacketDecoder bounded({rule, Rule::MP_PacketRule()});
    QCOMPARE(bounded.feed(QByteArray("XY12345678") + frame(), Endpoint()),
             QVector<QByteArray>({frame()}));
}

void PacketDecoderTests::serialCommands() {
    SerialPacketDecoder decoder;
    QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
    QVERIFY(decoder.feed("SET ", Endpoint()).isEmpty());
    QVERIFY(decoder.feed("1\rGET\r\rtail", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 3);
    QCOMPARE(commands.at(0).at(0).toByteArray(), QByteArray("SET 1\r"));
    QCOMPARE(commands.at(1).at(0).toByteArray(), QByteArray("GET\r"));
    QCOMPARE(commands.at(2).at(0).toByteArray(), QByteArray("\r"));
    QVERIFY(decoder.feed("\r", Endpoint()).isEmpty());
    QCOMPARE(commands.last().at(0).toByteArray(), QByteArray("tail\r"));
    QVERIFY(decoder.feed({}, Endpoint()).isEmpty());
}

void PacketDecoderTests::serialLimitAndReset() {
    SerialPacketDecoder decoder("\r", 4);
    QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
    QVERIFY(decoder.feed("abc\rtoolong\rOK\r", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 2);
    QCOMPARE(commands.at(0).at(0).toByteArray(), QByteArray("abc\r"));
    QCOMPARE(commands.at(1).at(0).toByteArray(), QByteArray("OK\r"));
    QVERIFY(decoder.feed("12345", Endpoint()).isEmpty());
    QVERIFY(decoder.feed("tail\rX\r", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 3);
    QCOMPARE(commands.last().at(0).toByteArray(), QByteArray("X\r"));
    QVERIFY(decoder.feed("12345", Endpoint()).isEmpty());
    decoder.reset();
    QVERIFY(decoder.feed("X\r", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 4);
    QVERIFY(decoder.feed("old", Endpoint()).isEmpty());
    decoder.reset();
    QVERIFY(decoder.feed("\r", Endpoint()).isEmpty());
    QCOMPARE(commands.last().at(0).toByteArray(), QByteArray("\r"));
}

void PacketDecoderTests::serialCustomTerminator() {
    SerialPacketDecoder decoder("\r\n", 6);
    QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
    QVERIFY(decoder.feed("CMD\r", Endpoint()).isEmpty());
    QVERIFY(decoder.feed("\nX\r\n", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 2);
    QCOMPARE(commands.at(0).at(0).toByteArray(), QByteArray("CMD\r\n"));
    QCOMPARE(commands.at(1).at(0).toByteArray(), QByteArray("X\r\n"));
    QVERIFY(decoder.feed("toolong\r", Endpoint()).isEmpty());
    QVERIFY(decoder.feed("\nOK\r\n", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 3);
    QCOMPARE(commands.last().at(0).toByteArray(), QByteArray("OK\r\n"));
}

void PacketDecoderTests::serialProtocolFrames() {
    QByteArray jcs(24, '\0');
    jcs.replace(0, 4, QByteArray::fromHex("fafbfafb"));
    const QByteArray stream = "COMMAND1\r" + frame() + '\r' + jcs + frame(0) + '\r';
    for (int split = 0; split <= stream.size(); ++split) {
        SerialPacketDecoder decoder;
        QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
        auto packets = decoder.feed(stream.left(split), Endpoint());
        packets += decoder.feed(stream.mid(split), Endpoint());
        QCOMPARE(packets, QVector<QByteArray>({frame(), jcs, frame(0)}));
        QCOMPARE(commands.count(), 1);
        QCOMPARE(commands.first().at(0).toByteArray(), QByteArray("COMMAND1\r"));
    }
    SerialPacketDecoder decoder;
    QVERIFY(decoder.feed(frame(), Endpoint()).isEmpty()); // Wait for terminator.
    QCOMPARE(decoder.feed("\r", Endpoint()), QVector<QByteArray>({frame()}));
    QVERIFY(decoder.feed(frame().left(8), Endpoint()).isEmpty());
    decoder.reset();
    QVERIFY(decoder.feed(frame().mid(8) + '\r', Endpoint()).isEmpty());
    QCOMPARE(decoder.feed(frame() + '\r', Endpoint()), QVector<QByteArray>({frame()}));

    QByteArray channel = frame();
    channel.replace(0, 4, QByteArray::fromHex("fa01fa01"));
    SerialPacketDecoder channelDecoder("\r", 65536,
        {Rule::JCS_Data_PacketRule(), Rule::JCS_Channel_PacketRule()});
    QCOMPARE(channelDecoder.feed(jcs + channel + '\r', Endpoint()),
             QVector<QByteArray>({jcs, channel}));
}

void PacketDecoderTests::serialRulesAndFallback() {
    PacketRule rule;
    rule.marker = "XY";
    rule.maxFrameSize = 8;
    rule.frameSize = customFrameSize;
    rule.validate = customFrameValid;
    SerialPacketDecoder decoder("\r", 65536, {rule, Rule::MP_PacketRule()});
    QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
    QSignalSpy errors(&decoder, &IPacketDecoder::errorOccurred);
    const QByteArray valid = QByteArray("XY") + char(4) + '!';
    QCOMPARE(decoder.feed(valid + '\r', Endpoint()), QVector<QByteArray>({valid}));
    const QVector<QByteArray> invalid = {frame().left(9), frame().left(15),
        frame() + "junk", QByteArray("noise") + frame(),
        QByteArray("XY") + char(4) + '?', QByteArray("XY") + char(9) + '!'};
    for (const auto &bytes : invalid) {
        QVERIFY(decoder.feed(bytes + '\r', Endpoint()).isEmpty());
        QCOMPARE(commands.last().at(0).toByteArray(), bytes + '\r');
    }
    QCOMPARE(commands.count(), invalid.size());
    QCOMPARE(errors.count(), 0); // Non-protocol commands are normal input.
}

void PacketDecoderTests::invalidConfiguration() {
    QVector<QVector<PacketRule>> invalidRules;
    invalidRules.append(QVector<PacketRule>());
    PacketRule emptyMarker = Rule::MP_PacketRule();
    emptyMarker.marker.clear();
    invalidRules.append({emptyMarker});
    PacketRule missingSize = Rule::MP_PacketRule();
    missingSize.frameSize = {};
    invalidRules.append({missingSize});
    PacketRule invalidLimit = Rule::MP_PacketRule();
    invalidLimit.maxFrameSize = invalidLimit.marker.size() - 1;
    invalidRules.append({invalidLimit});
    // Even when another rule is valid, reject the entire invalid configuration.
    invalidRules.append({Rule::MP_PacketRule(), missingSize});
    for (const QVector<PacketRule> &rules : invalidRules) {
        UdpPacketDecoder udp(rules);
        TcpPacketDecoder tcp(rules);
        SerialPacketDecoder serial("\r", 65536, rules);
        QSignalSpy udpErrors(&udp, &IPacketDecoder::errorOccurred);
        QSignalSpy tcpErrors(&tcp, &IPacketDecoder::errorOccurred);
        // Initialization happens after observers connect, not in constructors.
        QVERIFY(!udp.initialize());
        QVERIFY(!tcp.initialize());
        QVERIFY(!serial.initialize());
        QCOMPARE(udpErrors.count(), 1);
        QCOMPARE(tcpErrors.count(), 1);
        const DecoderError udpError = qvariant_cast<DecoderError>(udpErrors.first().at(0));
        const DecoderError tcpError = qvariant_cast<DecoderError>(tcpErrors.first().at(0));
        QCOMPARE(udpError.channel, Channel::Udp);
        QCOMPARE(tcpError.channel, Channel::Tcp);
        QCOMPARE(udpError.operation, QStringLiteral("initialize"));
        QCOMPARE(tcpError.operation, udpError.operation);
        QVERIFY(!udpError.message.isEmpty());
        QCOMPARE(tcpError.message, udpError.message);
        QVERIFY(udp.feed(frame(), Endpoint()).isEmpty());
        QVERIFY(tcp.feed(frame(), Endpoint()).isEmpty());
        tcp.reset();
        QVERIFY(!tcp.initialize());
        QVERIFY(tcp.feed(frame(), Endpoint()).isEmpty());
        QCOMPARE(udpErrors.count(), 1);
        QCOMPARE(tcpErrors.count(), 1);
    }
    SerialPacketDecoder emptyTerminator(QByteArray{}, 1);
    SerialPacketDecoder invalidSerialLimit("\r\n", 1);
    QSignalSpy serialErrors(&emptyTerminator, &IPacketDecoder::errorOccurred);
    QSignalSpy serialLimitErrors(&invalidSerialLimit, &IPacketDecoder::errorOccurred);
    QVERIFY(!emptyTerminator.initialize());
    QVERIFY(!invalidSerialLimit.initialize());
    QCOMPARE(serialErrors.count(), 1);
    QCOMPARE(serialLimitErrors.count(), 1);
    QCOMPARE(qvariant_cast<DecoderError>(serialErrors.first().at(0)).channel, Channel::Serial);
    QVERIFY(emptyTerminator.feed("CMD\r", Endpoint()).isEmpty());
    QVERIFY(invalidSerialLimit.feed("CMD\r\n", Endpoint()).isEmpty());
    emptyTerminator.reset();
    QVERIFY(!emptyTerminator.initialize());
    QVERIFY(emptyTerminator.feed("\r", Endpoint()).isEmpty());
    QCOMPARE(serialErrors.count(), 1);
    QVERIFY(UdpPacketDecoder().initialize());
    QVERIFY(TcpPacketDecoder().initialize());
    QVERIFY(SerialPacketDecoder().initialize());
    QVERIFY(createPacketDecoder(Channel::Udp));
    QVERIFY(createPacketDecoder(Channel::Tcp));
    QVERIFY(createPacketDecoder(Channel::Serial));
}

void PacketDecoderTests::decoderErrorSignals() {
    UdpPacketDecoder udp;
    QSignalSpy udpErrors(&udp, &IPacketDecoder::errorOccurred);
    QVERIFY(udp.feed("invalid", Endpoint()).isEmpty());
    QCOMPARE(udpErrors.count(), 1);
    const DecoderError error = qvariant_cast<DecoderError>(udpErrors.first().at(0));
    QCOMPARE(error.channel, Channel::Udp);
    QCOMPARE(error.operation, QStringLiteral("decode"));
    QVERIFY(!error.message.isEmpty());
    QCOMPARE(error.code, 0);
    QCOMPARE(udp.feed(frame(), Endpoint()), QVector<QByteArray>({frame()}));
    QCOMPARE(udpErrors.count(), 1);

    TcpPacketDecoder tcp;
    QSignalSpy tcpErrors(&tcp, &IPacketDecoder::errorOccurred);
    QVERIFY(tcp.feed(frame().left(1), Endpoint()).isEmpty());
    QCOMPARE(tcpErrors.count(), 0);
    QCOMPARE(tcp.feed(frame().mid(1), Endpoint()), QVector<QByteArray>({frame()}));
    QCOMPARE(tcpErrors.count(), 0);
    QCOMPARE(tcp.feed(QByteArray("noise") + frame(), Endpoint()), QVector<QByteArray>({frame()}));
    QCOMPARE(tcpErrors.count(), 1);
    QCOMPARE(qvariant_cast<DecoderError>(tcpErrors.first().at(0)).channel, Channel::Tcp);

    SerialPacketDecoder serial("\r", 4);
    QSignalSpy serialErrors(&serial, &IPacketDecoder::errorOccurred);
    QSignalSpy commands(&serial, &IPacketDecoder::commandReceived);
    QVERIFY(serial.feed("12345", Endpoint()).isEmpty());
    QCOMPARE(serialErrors.count(), 1);
    QVERIFY(serial.feed("more", Endpoint()).isEmpty());
    QCOMPARE(serialErrors.count(), 1);
    QVERIFY(serial.feed("\rOK\r", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 1);
    QCOMPARE(commands.last().at(0).toByteArray(), QByteArray("OK\r"));
    QCOMPARE(serialErrors.count(), 1);
    QCOMPARE(qvariant_cast<DecoderError>(serialErrors.first().at(0)).channel, Channel::Serial);
    QVERIFY(serial.feed("oversized\rX\r", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 2);
    QCOMPARE(commands.last().at(0).toByteArray(), QByteArray("X\r"));
    QCOMPARE(serialErrors.count(), 2);
}

void PacketDecoderTests::jcsChannelPackets() {
    const PacketRule rule = Rule::JCS_Channel_PacketRule();
    for (int channel = 1; channel <= 16; ++channel) {
        QByteArray packet = frame(2);
        packet[0] = packet[2] = char(0xFA);
        packet[1] = packet[3] = char(channel);
        UdpPacketDecoder udp({rule});
        QCOMPARE(udp.feed(packet, Endpoint()), QVector<QByteArray>({packet}));
        for (int split = 0; split <= packet.size(); ++split) {
            TcpPacketDecoder tcp({rule});
            QSignalSpy errors(&tcp, &IPacketDecoder::errorOccurred);
            QVector<QByteArray> packets = tcp.feed(packet.left(split), Endpoint());
            packets += tcp.feed(packet.mid(split), Endpoint());
            QCOMPARE(packets, QVector<QByteArray>({packet}));
            QCOMPARE(errors.count(), 0);
        }
    }

    QByteArray channelPacket = frame();
    channelPacket.replace(0, 4, QByteArray::fromHex("fa01fa01"));
    UdpPacketDecoder udp({rule});
    const QVector<QByteArray> badHeaders = {
        QByteArray::fromHex("fa00fa00"), QByteArray::fromHex("fa11fa11"),
        QByteArray::fromHex("fa01fa02"), QByteArray::fromHex("fa010001")};
    for (const QByteArray &header : badHeaders) {
        QByteArray bad = channelPacket;
        bad.replace(0, 4, header);
        QCOMPARE(rule.frameSize(bad), -1);
        QVERIFY(udp.feed(bad, Endpoint()).isEmpty());
    }

    // A fixed FA FB FA FB header takes priority over the FA candidate marker.
    QByteArray dataPacket(24,'\0'); dataPacket.replace(0,4,QByteArray::fromHex("fafbfafb")); dataPacket[4]=2; dataPacket[5]=1; dataPacket[20]=3;
    dataPacket += QByteArray::fromHex("00c0c14400d0c14400b8c144");
    UdpPacketDecoder dataUdp;
    QCOMPARE(dataUdp.feed(dataPacket, Endpoint()), QVector<QByteArray>({dataPacket}));
    const QByteArray stream = dataPacket + channelPacket + dataPacket;
    for (int split = 0; split <= stream.size(); ++split) {
        TcpPacketDecoder tcp({Rule::JCS_Data_PacketRule(), rule});
        QVector<QByteArray> packets = tcp.feed(stream.left(split), Endpoint());
        packets += tcp.feed(stream.mid(split), Endpoint());
        QCOMPARE(packets, QVector<QByteArray>({dataPacket, channelPacket, dataPacket}));
    }
}

void PacketDecoderTests::serialWavelengthCycles() {
    auto makeCycle = [](int ch, int startSensor, int count, float baseWl,
                        const QByteArray &eol = "\n") {
        QByteArray out;
        for (int s = startSensor; s < startSensor + count; ++s) {
            out += QString("CH%1_S%2=%3")
                       .arg(ch)
                       .arg(s)
                       .arg(double(baseWl) + s * 2.5, 0, 'f', 6)
                       .toLatin1();
            out += eol;
        }
        return out;
    };

    // 1. Mid-cycle startup discard + 2-cycle lock + arbitrary byte splitting + CRLF support.
    const QByteArray partialStartup = makeCycle(0, 2, 3, 1546.0f);
    const QByteArray cycle1 = makeCycle(0, 0, 5, 1541.0f);
    const QByteArray cycle2 = makeCycle(0, 0, 5, 1541.5f, "\r\n");
    const QByteArray cycle3 = makeCycle(0, 0, 5, 1542.0f);
    const QByteArray nextTrigger = "CH0_S0=1542.500000\n";
    const QByteArray fullStream = partialStartup + cycle1 + cycle2 + cycle3 + nextTrigger;

    {
        SerialPacketDecoder decoder;
        QSignalSpy errors(&decoder, &IPacketDecoder::errorOccurred);
        QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
        QVector<QByteArray> packets;
        for (char byte : fullStream)
            packets += decoder.feed(QByteArray(1, byte), Endpoint());
        // cycle1 locks expectation, cycle2 confirms lock & emits, cycle3 emits when nextTrigger arrives.
        QCOMPARE(packets.size(), 2);
        QCOMPARE(packets[0].split('\n').size(), 5);
        QCOMPARE(packets[1].split('\n').size(), 5);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(commands.count(), 0);
    }

    // 2. Drop-entire-cycle policy for missing first, middle, or last sensor, and malformed lines.
    SerialPacketDecoder decoder;
    QSignalSpy errors(&decoder, &IPacketDecoder::errorOccurred);
    QSignalSpy commands(&decoder, &IPacketDecoder::commandReceived);
    QCOMPARE(decoder.feed(partialStartup + cycle1 + cycle2, Endpoint()).size(), 0);
    QCOMPARE(decoder.feed(cycle3, Endpoint()).size(), 1); // Locked & emitted cycle2; cycle3 pending wrap.

    // Missing middle sensor (S0, S1, S3, S4): its opening S0 flushes cycle3 (1 packet),
    // then next S0 drops the incomplete missingMiddle cycle and reports 1 error.
    const QByteArray missingMiddle =
        "CH0_S0=1541.0\nCH0_S1=1543.5\nCH0_S3=1548.5\nCH0_S4=1551.0\n";
    QCOMPARE(decoder.feed(missingMiddle + "CH0_S0=1541.1\n", Endpoint()).size(), 1);
    QCOMPARE(errors.count(), 1);

    // Missing first sensor (S1..S4): since S0=1541.1 is already active, S1..S4 completes
    // an S0..S4? Wait: feed S1..S4 without S0 would pair with S0=1541.1! Test missing S0
    // directly after a complete wrap by sending S1..S4 right after another wrap:
    QVERIFY(decoder.feed("CH0_S1=1543.5\nCH0_S2=1546.0\nCH0_S3=1548.5\nCH0_S4=1551.0\n",
                         Endpoint())
                .isEmpty());
    // Now CH0_S0=1541.1 + S1..S4 was complete (1 packet). Now feed a cycle missing S0:
    // Start with S1 (note S1 <= S4 wraps!), followed by S2..S4 and then S0.
    QCOMPARE(decoder.feed("CH0_S1=1543.5\nCH0_S2=1546.0\nCH0_S3=1548.5\nCH0_S4=1551.0\n",
                          Endpoint())
                 .size(),
             1); // S1 <= S4 flushed previous valid cycle; S1..S4 is now pending.
    QVERIFY(decoder.feed("CH0_S0=1541.2\n", Endpoint()).isEmpty()); // Drops S1..S4 cycle!
    QCOMPARE(errors.count(), 2);

    // Missing last sensor (S0..S3 instead of 5 sensors) -> drop entire cycle + report error.
    QVERIFY(decoder.feed("CH0_S1=1543.7\nCH0_S2=1546.2\nCH0_S3=1548.7\nCH0_S0=1541.3\n",
                         Endpoint())
                .isEmpty());
    QCOMPARE(errors.count(), 3);

    // Malformed line inside cycle -> drop entire cycle + report error.
    const QByteArray malformedCycle =
        "CH0_S1=1543.5\nCH0_S2=bad\nCH0_S3=1548.5\nCH0_S4=1551.0\n";
    QVERIFY(decoder.feed(malformedCycle + "CH0_S0=1541.4\n", Endpoint()).isEmpty());
    QCOMPARE(errors.count(), 4);

    // Next valid complete cycle recovers immediately when wrapped.
    QVERIFY(decoder.feed("CH0_S1=1543.5\nCH0_S2=1546.0\nCH0_S3=1548.5\nCH0_S4=1551.0\n",
                         Endpoint())
                .isEmpty());
    const auto recovered = decoder.feed("CH0_S0=1549.000000\n", Endpoint());
    QCOMPARE(recovered.size(), 1);
    QCOMPARE(errors.count(), 4);

    // 3. Re-locking after 3 consecutive consistent new-layout cycles (e.g. 3 sensors).
    // Currently CH0_S0=1549.0 is pending in current cycle.
    const QByteArray layout3 = makeCycle(0, 0, 3, 1550.0f);
    // Finish cycle #1 (S1, S2) then wrap with layout3 (#1 mismatch), #2 mismatch, #3 relocks & emits.
    QVERIFY(decoder.feed("CH0_S1=1552.5\nCH0_S2=1555.0\n" + layout3 + layout3, Endpoint()).isEmpty());
    const auto relocked = decoder.feed("CH0_S0=1550.000000\n", Endpoint());
    QCOMPARE(relocked.size(), 1);
    QCOMPARE(relocked.first().split('\n').size(), 3);
    QCOMPARE(errors.count(), 6);

    // 4. Non-wavelength serial commands still emit commandReceived after reset.
    decoder.reset();
    QVERIFY(decoder.feed("OK\r", Endpoint()).isEmpty());
    QCOMPARE(commands.count(), 1);
    QCOMPARE(commands.first().at(0).toByteArray(), QByteArray("OK\r"));
}

QTEST_GUILESS_MAIN(PacketDecoderTests)
#include "packet_decoder_tests.moc"
