#include "replay/readers/ImuReplayReader.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>

namespace fosd {
namespace replay {
namespace {

QStringList findSiblingCsvs(const QString &path, QVector<quint8> *addresses) {
    const QFileInfo info(path);
    const QString dirPath = info.absolutePath();
    QString base = info.completeBaseName();
    static const QRegularExpression suffixRe(QStringLiteral("_0x([0-9a-fA-F]{2})$"));
    const auto match = suffixRe.match(base);
    if (match.hasMatch())
        base = base.left(match.capturedStart());

    const QDir dir(dirPath);
    const QRegularExpression fileRe(
        QStringLiteral("^%1_0x([0-9a-fA-F]{2})\\.csv$").arg(QRegularExpression::escape(base)));
    QStringList files;
    for (const QFileInfo &entry : dir.entryInfoList(QStringList{QStringLiteral("*.csv")}, QDir::Files)) {
        const auto m = fileRe.match(entry.fileName());
        if (!m.hasMatch())
            continue;
        bool ok = false;
        const uint addr = m.captured(1).toUInt(&ok, 16);
        if (!ok || addr > 0xFF)
            continue;
        files.append(entry.absoluteFilePath());
        if (addresses)
            addresses->append(quint8(addr));
    }
    return files;
}

} // namespace

bool ImuReplayReader::hasSiblingCsvFiles(const QString &basePath) {
    return !findSiblingCsvs(basePath, nullptr).isEmpty();
}

bool ImuReplayReader::loadCsvSet(const QString &path, QString *error) {
    QVector<quint8> addrs;
    const QStringList files = findSiblingCsvs(path, &addrs);
    if (files.isEmpty()) {
        if (error)
            *error = QStringLiteral("No sibling IMU CSV files (<base>_0x*.csv) found near: %1")
                         .arg(path);
        return false;
    }

    for (int f = 0; f < files.size(); ++f) {
        QFile file(files[f]);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = file.errorString();
            return false;
        }
        const QByteArray metaLine = file.readLine().trimmed();
        if (!metaLine.contains("schema=fosd.imu.v2")) {
            if (error)
                *error = QStringLiteral("IMU CSV does not use fosd.imu.v2 schema: %1").arg(files[f]);
            return false;
        }
        for (const auto &tok : metaLine.split(' ')) {
            if (tok.startsWith("session_id=") && m_meta.sessionId.isEmpty())
                m_meta.sessionId = QString::fromUtf8(tok.mid(11));
            else if (tok.startsWith("start_utc=") && !m_meta.startUtc.isValid())
                m_meta.startUtc = QDateTime::fromString(QString::fromUtf8(tok.mid(10)), Qt::ISODateWithMs).toUTC();
        }
        QByteArray headerLine = file.readLine().trimmed();
        const QStringList headers = QString::fromUtf8(headerLine).split(',');
        const int tsCol = headers.indexOf(QStringLiteral("ts_utc"));
        const int addrCol = headers.indexOf(QStringLiteral("address"));
        const int qwCol = headers.indexOf(QStringLiteral("qw"));
        if (tsCol < 0) {
            if (error)
                *error = QStringLiteral("IMU CSV missing ts_utc column: %1").arg(files[f]);
            return false;
        }
        const bool hasQuat = (qwCol >= 0 && qwCol + 3 < headers.size());
        m_meta.hasQuaternion = m_meta.hasQuaternion || hasQuat;

        auto &stream = m_streams[addrs[f]];
        while (!file.atEnd()) {
            QByteArray line = file.readLine().trimmed();
            if (line.isEmpty())
                continue;
            const auto parts = line.split(',');
            if (parts.size() != headers.size())
                continue;
            core::ImuQuaternionSample sample;
            sample.address = addrs[f];
            if (addrCol >= 0) {
                bool ok = false;
                const uint parsed = QString::fromUtf8(parts[addrCol]).toUInt(&ok, 0);
                if (ok && parsed <= 0xFF)
                    sample.address = quint8(parsed);
            }
            sample.receivedAtUtc =
                QDateTime::fromString(QString::fromUtf8(parts[tsCol]), Qt::ISODateWithMs).toUTC();
            if (!sample.receivedAtUtc.isValid())
                continue;
            if (hasQuat) {
                for (int axis = 0; axis < 4; ++axis)
                    sample.quaternionWxyz[size_t(axis)] = parts[qwCol + axis].toDouble();
            }
            stream.append(sample);
        }
    }
    return true;
}

bool ImuReplayReader::loadSqlite(const QString &path, QString *error) {
    const QString conn = QStringLiteral("fosd.replay.imu.%1").arg(QUuid::createUuid().toString());
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            if (error)
                *error = db.lastError().text();
        } else {
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT key, value FROM session_meta"))) {
                while (q.next()) {
                    const QString key = q.value(0).toString();
                    const QString val = q.value(1).toString();
                    if (key == QStringLiteral("schema_id"))
                        m_meta.schemaId = val;
                    else if (key == QStringLiteral("session_id"))
                        m_meta.sessionId = val;
                    else if (key == QStringLiteral("start_utc"))
                        m_meta.startUtc = QDateTime::fromString(val, Qt::ISODateWithMs).toUTC();
                }
            }
            static const QRegularExpression tableRe(QStringLiteral("^imu_0x([0-9a-fA-F]{2})$"));
            QList<QPair<quint8, QString>> tables;
            if (q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table'"))) {
                while (q.next()) {
                    const QString name = q.value(0).toString();
                    const auto m = tableRe.match(name);
                    if (m.hasMatch())
                        tables.append({quint8(m.captured(1).toUInt(nullptr, 16)), name});
                }
            }
            for (const auto &entry : tables) {
                QSqlQuery pragma(db);
                QStringList cols;
                if (pragma.exec(QStringLiteral("PRAGMA table_info(\"%1\")").arg(entry.second))) {
                    while (pragma.next())
                        cols.append(pragma.value(1).toString());
                }
                const int tsCol = cols.indexOf(QStringLiteral("ts_utc"));
                const int qwCol = cols.indexOf(QStringLiteral("qw"));
                if (tsCol < 0)
                    continue;
                const bool hasQuat = (qwCol >= 0 && qwCol + 3 < cols.size());
                m_meta.hasQuaternion = m_meta.hasQuaternion || hasQuat;
                QSqlQuery rows(db);
                const QString select = hasQuat
                                           ? QStringLiteral("SELECT ts_utc, qw, qx, qy, qz FROM \"%1\" ORDER BY id")
                                                 .arg(entry.second)
                                           : QStringLiteral("SELECT ts_utc FROM \"%1\" ORDER BY id")
                                                 .arg(entry.second);
                if (!rows.exec(select))
                    continue;
                auto &stream = m_streams[entry.first];
                while (rows.next()) {
                    core::ImuQuaternionSample sample;
                    sample.address = entry.first;
                    sample.receivedAtUtc =
                        QDateTime::fromString(rows.value(0).toString(), Qt::ISODateWithMs).toUTC();
                    if (!sample.receivedAtUtc.isValid())
                        continue;
                    if (hasQuat) {
                        for (int axis = 0; axis < 4; ++axis)
                            sample.quaternionWxyz[size_t(axis)] = rows.value(1 + axis).toDouble();
                    }
                    stream.append(sample);
                }
            }
            ok = !m_streams.isEmpty();
            if (!ok && error)
                *error = QStringLiteral("No IMU address tables (imu_0x*) found in SQLite DB");
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return ok;
}

void ImuReplayReader::finalizeTimeline() {
    m_meta.imuAddresses.clear();
    QVector<qint64> allUtcMs;
    for (auto it = m_streams.begin(); it != m_streams.end(); ++it) {
        if (it.value().isEmpty())
            continue;
        std::sort(it.value().begin(), it.value().end(),
                  [](const core::ImuQuaternionSample &a, const core::ImuQuaternionSample &b) {
                      return a.receivedAtUtc < b.receivedAtUtc;
                  });
        m_meta.imuAddresses.append(it.key());
        for (const auto &s : it.value())
            allUtcMs.append(s.receivedAtUtc.toMSecsSinceEpoch());
    }
    std::sort(allUtcMs.begin(), allUtcMs.end());
    allUtcMs.erase(std::unique(allUtcMs.begin(), allUtcMs.end()), allUtcMs.end());
    if (!allUtcMs.isEmpty()) {
        const qint64 originMs = allUtcMs.first();
        m_originUtc = QDateTime::fromMSecsSinceEpoch(originMs, Qt::UTC);
        if (!m_meta.startUtc.isValid())
            m_meta.startUtc = m_originUtc;
        m_timelineMs.reserve(allUtcMs.size());
        for (qint64 utcMs : allUtcMs)
            m_timelineMs.append(utcMs - originMs);
        m_meta.durationMs = m_timelineMs.last();
    }
    m_meta.frameCount = m_timelineMs.size();
}

bool ImuReplayReader::open(const QString &path, QString *error) {
    close();
    if (error)
        error->clear();
    m_meta = ReplayMeta();
    m_meta.kind = ReplaySourceKind::Imu;
    m_meta.schemaId = QStringLiteral("fosd.imu.v2");
    m_meta.path = path;

    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool loaded = suffix == QStringLiteral("csv") ? loadCsvSet(path, error)
                                                        : loadSqlite(path, error);
    if (!loaded) {
        close();
        return false;
    }
    finalizeTimeline();
    if (m_timelineMs.isEmpty()) {
        if (error)
            *error = QStringLiteral("IMU replay source contains no valid timestamped samples");
        close();
        return false;
    }
    return true;
}

void ImuReplayReader::close() {
    m_streams.clear();
    m_timelineMs.clear();
    m_originUtc = QDateTime();
    m_meta = ReplayMeta();
}

bool ImuReplayReader::readFrameAt(qint64 index, ReplayFrame *out, QString *error) {
    if (error)
        error->clear();
    if (!isOpen() || !out || index < 0 || index >= m_timelineMs.size()) {
        if (error)
            *error = QStringLiteral("IMU replay frame index out of range: %1").arg(index);
        return false;
    }
    const qint64 tsMs = m_timelineMs[int(index)];
    const QDateTime playheadUtc = m_originUtc.addMSecs(tsMs);

    ReplayFrame frame;
    frame.index = index;
    frame.timestampMs = tsMs;
    frame.source = QStringLiteral("replay.imu.zoh");

    auto imu = std::make_shared<core::ImuFrame>();
    imu->sequence = quint64(index + 1);
    int presentCount = 0;

    // Strict Zero-Order Hold: for each address, take the latest sample <= playheadUtc.
    for (auto it = m_streams.constBegin(); it != m_streams.constEnd(); ++it) {
        const auto &samples = it.value();
        const auto pos = std::upper_bound(
            samples.cbegin(), samples.cend(), playheadUtc,
            [](const QDateTime &t, const core::ImuQuaternionSample &s) {
                return t < s.receivedAtUtc;
            });
        if (pos == samples.cbegin())
            continue;
        const auto &held = *(pos - 1);
        frame.imuSamples.append(held);
        if (held.address >= core::ImuFirstAddress && held.address <= core::ImuLastAddress) {
            imu->samples[size_t(held.address - core::ImuFirstAddress)] = held;
            ++presentCount;
        }
    }

    if (presentCount == core::ImuCount) {
        auto snap = std::make_shared<core::FrameSnapshot>();
        snap->protocolId = QStringLiteral("fosd.imu.replay");
        snap->revision = quint64(index + 1);
        snap->receivedAtUtc = playheadUtc;
        snap->source.transport = core::TransportKind::Serial;
        snap->source.address = QStringLiteral("replay");
        snap->data = imu;
        frame.imuFrame = std::move(snap);
    }

    frame.valid = !frame.imuSamples.isEmpty();
    *out = std::move(frame);
    return true;
}

qint64 ImuReplayReader::findIndexByTime(qint64 timestampMs) const {
    if (m_timelineMs.isEmpty())
        return -1;
    const auto it = std::lower_bound(m_timelineMs.cbegin(), m_timelineMs.cend(), timestampMs);
    if (it == m_timelineMs.cend())
        return m_timelineMs.size() - 1;
    return qint64(it - m_timelineMs.cbegin());
}

} // namespace replay
} // namespace fosd
