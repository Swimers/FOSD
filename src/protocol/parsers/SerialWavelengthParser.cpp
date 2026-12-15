#include "SerialWavelengthParser.h"
#include <QSet>
#include <cmath>
#include <limits>
#include <utility>

namespace fosd {
namespace protocol {
namespace {

core::FrameDataPtr fail(QString *error, const QString &message) {
    if (error)
        *error = message;
    return {};
}

bool failBool(QString *error, const QString &message) {
    if (error)
        *error = message;
    return false;
}

bool parseLine(const QByteArray &rawLine, int *channelZeroBased, int *sensorZeroBased,
               float *wavelength, QString *error) {
    const QByteArray line = rawLine.trimmed();
    if (!line.startsWith("CH"))
        return failBool(error, QStringLiteral("Serial wavelength line must start with CH"));

    const int underscore = line.indexOf("_S", 2);
    if (underscore <= 2)
        return failBool(error, QStringLiteral("Missing _S separator in serial wavelength line"));

    const int eq = line.indexOf('=', underscore + 2);
    if (eq <= underscore + 2)
        return failBool(error, QStringLiteral("Missing = separator in serial wavelength line"));

    bool chOk = false;
    bool sOk = false;
    const int ch = line.mid(2, underscore - 2).toInt(&chOk, 10);
    const int s = line.mid(underscore + 2, eq - (underscore + 2)).toInt(&sOk, 10);
    if (!chOk || !sOk || ch < 0 || ch > 254 || s < 0 || s > 254)
        return failBool(error, QStringLiteral("Invalid 0-based channel or sensor index (expected 0..254)"));

    const QByteArray valueBytes = line.mid(eq + 1);
    if (valueBytes.isEmpty())
        return failBool(error, QStringLiteral("Missing wavelength value"));

    bool wlOk = false;
    const double wl = valueBytes.toDouble(&wlOk);
    if (!wlOk || !std::isfinite(wl) || wl <= 0.0 ||
        wl > double(std::numeric_limits<float>::max())) {
        return failBool(error, QStringLiteral("Wavelength must be a positive finite number"));
    }

    *channelZeroBased = ch;
    *sensorZeroBased = s;
    *wavelength = static_cast<float>(wl);
    return true;
}

} // namespace

QString SerialWavelengthParser::protocolId() const {
    return QStringLiteral("serial.wavelength");
}

bool SerialWavelengthParser::matches(const QByteArray &packet) const {
    const QByteArray trimmed = packet.trimmed();
    if (!trimmed.startsWith("CH"))
        return false;
    const int nl = trimmed.indexOf('\n');
    const QByteArray firstLine = (nl >= 0 ? trimmed.left(nl) : trimmed).trimmed();
    const int underscore = firstLine.indexOf("_S", 2);
    if (underscore <= 2)
        return false;
    bool ok = false;
    const int ch = firstLine.mid(2, underscore - 2).toInt(&ok, 10);
    return ok && ch >= 0 && ch <= 254 && firstLine.indexOf('=', underscore + 2) > underscore + 2;
}

core::FrameDataPtr SerialWavelengthParser::parse(const QByteArray &packet, QString *error) const {
    if (error)
        error->clear();

    const QList<QByteArray> lines = packet.split('\n');
    core::WavelengthFrame frame;
    frame.version = 1;
    frame.dataType = 1;
    frame.records.reserve(lines.size());

    QSet<quint16> seen;
    for (const QByteArray &rawLine : lines) {
        if (rawLine.trimmed().isEmpty())
            continue;
        int ch = 0;
        int s = 0;
        float wl = 0.0f;
        if (!parseLine(rawLine, &ch, &s, &wl, error))
            return {};

        const quint16 key = static_cast<quint16>((ch << 8) | s);
        if (seen.contains(key)) {
            return fail(error, QStringLiteral("Duplicate sensor CH%1_S%2 in serial wavelength frame")
                                   .arg(ch)
                                   .arg(s));
        }
        seen.insert(key);

        core::WavelengthRecord record;
        record.channel = static_cast<quint8>(ch + 1);
        record.sensor = static_cast<quint8>(s + 1);
        record.wavelength = wl;
        frame.records.append(record);
    }

    if (frame.records.isEmpty())
        return fail(error, QStringLiteral("Serial wavelength frame contains no records"));

    frame.recordCount = static_cast<quint16>(frame.records.size());
    return std::make_shared<const core::WavelengthFrame>(std::move(frame));
}

} // namespace protocol
} // namespace fosd
