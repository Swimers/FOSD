#include "PacketDecoders.h"

#include <QtEndian>
#include <cmath>
#include <utility>

namespace fosd {
namespace communication {
namespace {
QString checkRules(const QVector<PacketRule> &rules) {
    if (rules.isEmpty())
        return QStringLiteral("At least one packet rule is required");
    for (int index = 0; index < rules.size(); ++index) {
        const PacketRule &rule = rules.at(index);
        if (rule.marker.isEmpty() || !rule.frameSize || rule.maxFrameSize < rule.marker.size())
            return QStringLiteral("Invalid packet framing rule at index %1").arg(index);
    }
    return {};
}

bool validSize(const PacketRule &rule, int size) {
    return size >= rule.marker.size() && size <= rule.maxFrameSize;
}

// Retain only bytes which can become a marker on the next feed().
int markerSuffixSize(const QByteArray &bytes, const QVector<PacketRule> &rules) {
    int keep = 0;
    for (const PacketRule &rule : rules) {
        const int limit = qMin(bytes.size(), rule.marker.size() - 1);
        for (int size = limit; size > keep; --size) {
            if (bytes.endsWith(rule.marker.left(size))) {
                keep = size;
                break;
            }
        }
    }
    return keep;
}

} // namespace

namespace Rule {
PacketRule JCS_Data_PacketRule() {
    const int headerSize = 24;
    const int recordSize = 4;
    PacketRule rule;
    rule.marker = QByteArray::fromHex("fafbfafb");
    rule.maxFrameSize = headerSize + 255 * recordSize;
    rule.frameSize = [headerSize, recordSize](const QByteArray &bytes) -> int {
        if (bytes.size() < headerSize)
            return 0;
        const uchar *data = reinterpret_cast<const uchar *>(bytes.constData());
        int sensors = 0;
        for (int channel = 0; channel < 16; ++channel)
            sensors += data[4 + channel];
        if (sensors != data[20])
            return -1;
        return headerSize + int(data[20]) * recordSize;
    };
    return rule;
}

PacketRule JCS_Channel_PacketRule() {
    const int headerSize = 10;
    const int recordSize = 6;
    const int maxChannel = 16;
    PacketRule rule;
    rule.marker = QByteArray::fromHex("fa");
    rule.maxFrameSize = headerSize + 65535 * recordSize;
    rule.frameSize = [headerSize, recordSize, maxChannel](const QByteArray &bytes) -> int {
        if (bytes.size() < 4)
            return 0;

        const uchar *data = reinterpret_cast<const uchar *>(bytes.constData());
        const uchar channel = data[1];
        if (data[0] != 0xFA || data[2] != 0xFA || channel < 1 || channel > maxChannel ||
            data[3] != channel)
            return -1;

        if (bytes.size() < headerSize)
            return 0;
        return headerSize + int(qFromLittleEndian<quint16>(data + 4)) * recordSize;
    };
    return rule;
}

PacketRule MP_PacketRule() {
    const int headerSize = 10;
    const int recordSize = 6;
    PacketRule rule;
    rule.marker = QByteArray::fromHex("5aa5");
    rule.maxFrameSize = headerSize + 65535 * recordSize;
    rule.frameSize = [headerSize, recordSize](const QByteArray &bytes) -> int {
        if (bytes.size() < headerSize)
            return 0;
        const uchar *data = reinterpret_cast<const uchar *>(bytes.constData());
        return headerSize + int(qFromLittleEndian<quint16>(data + 4)) * recordSize;
    };
    return rule;
}

} // namespace Rule

UdpPacketDecoder::UdpPacketDecoder(QVector<PacketRule> rules)
    : IPacketDecoder(Channel::Udp), m_rules(std::move(rules)) {
}

QString UdpPacketDecoder::validateConfiguration() const {
    return checkRules(m_rules);
}

QVector<QByteArray> UdpPacketDecoder::feed(const QByteArray &bytes, const Endpoint &peer) {
    Q_UNUSED(peer)
    if (!initialize())
        return {};
    for (const PacketRule &rule : m_rules) {
        if (!bytes.startsWith(rule.marker))
            continue;
        const int size = rule.frameSize(bytes);
        if (rule.marker == QByteArray::fromHex("fafbfafb") && validSize(rule, size) && bytes.size() >= size)
            return {bytes.left(size)};
        if (validSize(rule, size) && size == bytes.size() &&
            (!rule.validate || rule.validate(bytes)))
            return {bytes};
    }
    reportError(QStringLiteral("decode"),
                QStringLiteral("Invalid UDP packet header, length or validation"));
    return {};
}

TcpPacketDecoder::TcpPacketDecoder(QVector<PacketRule> rules)
    : IPacketDecoder(Channel::Tcp), m_rules(std::move(rules)) {
}

QString TcpPacketDecoder::validateConfiguration() const {
    return checkRules(m_rules);
}

QVector<QByteArray> TcpPacketDecoder::feed(const QByteArray &bytes, const Endpoint &peer) {
    Q_UNUSED(peer)
    if (!initialize())
        return {};
    m_buffer.append(bytes);
    QVector<QByteArray> packets;
    while (!m_buffer.isEmpty()) {
        int start = -1;
        const PacketRule *matched = nullptr;
        for (const PacketRule &rule : m_rules) {
            const int pos = m_buffer.indexOf(rule.marker);
            // Rule order decides ties. Prefer distinct, non-overlapping markers.
            if (pos >= 0 && (start < 0 || pos < start)) {
                start = pos;
                matched = &rule;
            }
        }
        if (!matched) {
            const int keep = markerSuffixSize(m_buffer, m_rules);
            if (m_buffer.size() > keep)
                reportError(QStringLiteral("decode"),
                            QStringLiteral("Discarded bytes without a TCP packet header"));
            m_buffer = m_buffer.right(keep);
            break;
        }
        if (start > 0) {
            reportError(QStringLiteral("decode"),
                        QStringLiteral("Discarded bytes before TCP packet header"));
            m_buffer.remove(0, start);
        }
        const int size = matched->frameSize(m_buffer);
        if (size == 0 && m_buffer.size() < matched->maxFrameSize)
            break;
        if (!validSize(*matched, size)) {
            reportError(QStringLiteral("decode"), QStringLiteral("Invalid TCP frame length"));
            m_buffer.remove(0, 1);
            continue;
        }
        if (m_buffer.size() < size)
            break;
        const QByteArray packet = m_buffer.left(size);
        if (matched->validate && !matched->validate(packet)) {
            reportError(QStringLiteral("decode"), QStringLiteral("TCP packet validation failed"));
            m_buffer.remove(0, 1);
            continue;
        }
        packets.append(packet);
        m_buffer.remove(0, size);
    }
    return packets;
}

void TcpPacketDecoder::reset() {
    m_buffer.clear();
}

SerialPacketDecoder::SerialPacketDecoder(QByteArray terminator, int maxFrameSize,
                                         QVector<PacketRule> rules)
    : IPacketDecoder(Channel::Serial), m_rules(std::move(rules)),
      m_terminator(std::move(terminator)),
      m_maxFrameSize(maxFrameSize) {
}

namespace {
bool parseChannelSensorPrefix(const QByteArray &trimmed, quint8 *channel, quint8 *sensor,
                              int *equalsPos) {
    // Expected prefix: CH<n>_S<i>= where 0 <= n, i <= 254.
    if (!trimmed.startsWith("CH"))
        return false;
    const int underscore = trimmed.indexOf("_S", 2);
    if (underscore <= 2)
        return false;
    const int eq = trimmed.indexOf('=', underscore + 2);
    if (eq <= underscore + 2)
        return false;
    bool chOk = false;
    bool sOk = false;
    const int ch = trimmed.mid(2, underscore - 2).toInt(&chOk, 10);
    const int s = trimmed.mid(underscore + 2, eq - (underscore + 2)).toInt(&sOk, 10);
    if (!chOk || !sOk || ch < 0 || ch > 254 || s < 0 || s > 254)
        return false;
    if (channel)
        *channel = static_cast<quint8>(ch);
    if (sensor)
        *sensor = static_cast<quint8>(s);
    if (equalsPos)
        *equalsPos = eq;
    return true;
}

bool parseWavelengthLine(const QByteArray &rawLine, quint8 *channel, quint8 *sensor) {
    const QByteArray trimmed = rawLine.trimmed();
    int eq = -1;
    if (!parseChannelSensorPrefix(trimmed, channel, sensor, &eq))
        return false;
    const QByteArray valueBytes = trimmed.mid(eq + 1);
    if (valueBytes.isEmpty())
        return false;
    bool valOk = false;
    const double wl = valueBytes.toDouble(&valOk);
    return valOk && std::isfinite(wl) && wl > 0.0;
}

bool hasContiguousCycleSensors(const QVector<quint8> &channels, const QVector<quint8> &sensors) {
    if (channels.isEmpty() || channels.size() != sensors.size())
        return false;
    for (int idx = 0; idx < channels.size(); ++idx) {
        if (idx == 0 || channels[idx] != channels[idx - 1]) {
            if (sensors[idx] != 0)
                return false;
        } else if (sensors[idx] != quint8(sensors[idx - 1] + 1)) {
            return false;
        }
    }
    return true;
}

QByteArray joinLines(const QVector<QByteArray> &lines) {
    QByteArray out;
    int total = lines.size() > 1 ? lines.size() - 1 : 0;
    for (const QByteArray &line : lines)
        total += line.size();
    out.reserve(total);
    for (int idx = 0; idx < lines.size(); ++idx) {
        if (idx > 0)
            out.append('\n');
        out.append(lines[idx]);
    }
    return out;
}
} // namespace

bool SerialPacketDecoder::looksLikeWavelengthPrefix(const QByteArray &bytes) const {
    const QByteArray trimmed = bytes.trimmed();
    if (!trimmed.startsWith("CH"))
        return false;
    const int underscore = trimmed.indexOf("_S", 2);
    if (underscore <= 2)
        return false;
    bool ok = false;
    const int ch = trimmed.mid(2, underscore - 2).toInt(&ok, 10);
    return ok && ch >= 0 && ch <= 254;
}

int SerialPacketDecoder::findNextTerminator(int *termSize, bool *isWavelengthLine) const {
    const int termPos = m_buffer.indexOf(m_terminator);
    if (m_terminator != QByteArray("\r")) {
        *termSize = m_terminator.size();
        *isWavelengthLine = false;
        return termPos;
    }

    const int lfPos = m_buffer.indexOf('\n');
    if (lfPos >= 0 && (termPos < 0 || lfPos < termPos)) {
        const QByteArray candidate = m_buffer.left(lfPos);
        if (!m_wlCurrentLines.isEmpty() || m_wlState != WavelengthSyncState::Unsynced ||
            looksLikeWavelengthPrefix(candidate)) {
            *termSize = 1;
            *isWavelengthLine = true;
            return lfPos;
        }
    }
    if (termPos >= 0) {
        const QByteArray candidate = m_buffer.left(termPos);
        if (!m_wlCurrentLines.isEmpty() || m_wlState != WavelengthSyncState::Unsynced ||
            looksLikeWavelengthPrefix(candidate)) {
            *termSize = (termPos + 1 < m_buffer.size() && m_buffer.at(termPos + 1) == '\n') ? 2 : 1;
            *isWavelengthLine = true;
            return termPos;
        }
    }
    *termSize = m_terminator.size();
    *isWavelengthLine = false;
    return termPos;
}

QString SerialPacketDecoder::processWavelengthLine(const QByteArray &line,
                                                   QByteArray *completedFrame) {
    completedFrame->clear();
    const QByteArray trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return {};

    quint8 ch = 0;
    quint8 sensor = 0;
    if (!parseWavelengthLine(trimmed, &ch, &sensor)) {
        m_wlCorrupted = true;
        return QStringLiteral("Invalid serial wavelength line: %1")
            .arg(QString::fromLatin1(trimmed.left(64)));
    }

    const WavelengthKey key{ch, sensor};
    bool wrapped = false;
    if (!m_wlCurrentLines.isEmpty()) {
        if (m_wlCurrentKeys.contains(key) || key <= m_wlCurrentKeys.last())
            wrapped = true;
    }

    QString cycleError;
    if (wrapped) {
        if (m_wlState == WavelengthSyncState::Unsynced) {
            // Discard initial partial cycle captured mid-sweep after port open.
            m_wlState = WavelengthSyncState::Locking;
        } else if (m_wlCorrupted) {
            m_wlCandidateKeys.clear();
            m_wlCandidateCount = 0;
        } else {
            QVector<quint8> chs;
            QVector<quint8> sens;
            chs.reserve(m_wlCurrentKeys.size());
            sens.reserve(m_wlCurrentKeys.size());
            for (const auto &k : m_wlCurrentKeys) {
                chs.append(k.channel);
                sens.append(k.sensor);
            }
            if (!hasContiguousCycleSensors(chs, sens)) {
                m_wlCandidateKeys.clear();
                m_wlCandidateCount = 0;
                cycleError = QStringLiteral(
                    "Dropped incomplete serial wavelength cycle (missing or out-of-order sensor)");
            } else if (m_wlState == WavelengthSyncState::Locking) {
                if (m_wlExpectedKeys.isEmpty()) {
                    m_wlExpectedKeys = m_wlCurrentKeys;
                } else if (m_wlCurrentKeys == m_wlExpectedKeys) {
                    m_wlState = WavelengthSyncState::Locked;
                    *completedFrame = joinLines(m_wlCurrentLines);
                } else {
                    m_wlExpectedKeys = m_wlCurrentKeys;
                }
            } else {
                if (m_wlCurrentKeys == m_wlExpectedKeys) {
                    m_wlCandidateKeys.clear();
                    m_wlCandidateCount = 0;
                    *completedFrame = joinLines(m_wlCurrentLines);
                } else {
                    if (m_wlCurrentKeys == m_wlCandidateKeys) {
                        ++m_wlCandidateCount;
                    } else {
                        m_wlCandidateKeys = m_wlCurrentKeys;
                        m_wlCandidateCount = 1;
                    }
                    if (m_wlCandidateCount >= 3) {
                        m_wlExpectedKeys = m_wlCurrentKeys;
                        m_wlCandidateKeys.clear();
                        m_wlCandidateCount = 0;
                        *completedFrame = joinLines(m_wlCurrentLines);
                    } else {
                        cycleError = QStringLiteral(
                            "Dropped incomplete serial wavelength cycle (expected %1 sensors, got %2)")
                                         .arg(m_wlExpectedKeys.size())
                                         .arg(m_wlCurrentKeys.size());
                    }
                }
            }
        }
        m_wlCurrentLines.clear();
        m_wlCurrentKeys.clear();
        m_wlCorrupted = false;
    }

    m_wlCurrentLines.append(trimmed);
    m_wlCurrentKeys.append(key);
    return cycleError;
}

QString SerialPacketDecoder::validateConfiguration() const {
    if (m_terminator.isEmpty() || m_maxFrameSize < m_terminator.size())
        return QStringLiteral("Invalid serial framing configuration");
    return checkRules(m_rules);
}

QVector<QByteArray> SerialPacketDecoder::decodeFrame(const QByteArray &frame) const {
    QVector<QByteArray> packets;
    int offset = 0;
    while (offset < frame.size()) {
        const QByteArray remaining = frame.mid(offset);
        const PacketRule *matched = nullptr;
        for (const PacketRule &rule : m_rules) {
            if (remaining.startsWith(rule.marker)) {
                matched = &rule;
                break;
            }
        }
        if (!matched)
            return {};
        const int size = matched->frameSize(remaining);
        if (!validSize(*matched, size) || size > remaining.size())
            return {};
        const QByteArray packet = remaining.left(size);
        if (matched->validate && !matched->validate(packet))
            return {};
        packets.append(packet);
        offset += size;
    }
    return packets;
}

QVector<QByteArray> SerialPacketDecoder::feed(const QByteArray &bytes, const Endpoint &peer) {
    if (!initialize())
        return {};
    m_buffer.append(bytes);
    QVector<QByteArray> packets;
    for (;;) {
        if (m_wlState != WavelengthSyncState::Unsynced || !m_wlCurrentLines.isEmpty()) {
            while (m_buffer.startsWith('\n'))
                m_buffer.remove(0, 1);
        }
        int termSize = m_terminator.size();
        bool isWavelength = false;
        const int pos = findNextTerminator(&termSize, &isWavelength);
        if (pos < 0) {
            if (!m_discarding && m_buffer.size() > m_maxFrameSize) {
                reportError(QStringLiteral("decode"),
                            QStringLiteral("Serial command exceeds maximum frame size"));
                m_discarding = true;
                if (!m_wlCurrentLines.isEmpty())
                    m_wlCorrupted = true;
            }
            if (m_discarding) {
                const int keep = qMax(0, m_terminator.size() - 1);
                m_buffer = m_buffer.right(keep);
            }
            break;
        }
        const int size = pos + termSize;
        if (!m_discarding && size <= m_maxFrameSize) {
            if (isWavelength) {
                QByteArray completed;
                const QString wlError = processWavelengthLine(m_buffer.left(pos), &completed);
                if (!wlError.isEmpty())
                    reportError(QStringLiteral("decode"), wlError);
                if (!completed.isEmpty())
                    packets.append(completed);
            } else {
                const QByteArray frame = m_buffer.left(size);
                const auto decoded = decodeFrame(frame.left(pos));
                // Classify the entire delimited frame atomically: never publish a
                // valid prefix and silently lose an invalid suffix.
                if (decoded.isEmpty())
                    emit commandReceived(frame, peer);
                else
                    packets += decoded;
            }
        } else if (!m_discarding) {
            reportError(QStringLiteral("decode"),
                        QStringLiteral("Serial command exceeds maximum frame size"));
            if (!m_wlCurrentLines.isEmpty())
                m_wlCorrupted = true;
        }
        m_buffer.remove(0, size);
        m_discarding = false;
    }
    return packets;
}

void SerialPacketDecoder::reset() {
    m_buffer.clear();
    m_discarding = false;
    m_wlState = WavelengthSyncState::Unsynced;
    m_wlCorrupted = false;
    m_wlCurrentLines.clear();
    m_wlCurrentKeys.clear();
    m_wlExpectedKeys.clear();
    m_wlCandidateKeys.clear();
    m_wlCandidateCount = 0;
}

std::unique_ptr<IPacketDecoder> createPacketDecoder(Channel channel) {
    switch (channel) {
        case Channel::Udp:
            return std::unique_ptr<IPacketDecoder>(new UdpPacketDecoder);
        case Channel::Tcp:
            return std::unique_ptr<IPacketDecoder>(new TcpPacketDecoder);
        case Channel::Serial:
            return std::unique_ptr<IPacketDecoder>(new SerialPacketDecoder);
    }
    return nullptr;
}

} // namespace communication
} // namespace fosd
