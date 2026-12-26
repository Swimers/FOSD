#include "replay/readers/SqliteReplayReader.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace fosd {
namespace replay {
namespace {

double variantDouble(const QVariant &v) {
    if (!v.isValid() || v.isNull())
        return std::numeric_limits<double>::quiet_NaN();
    if (v.typeId() == QMetaType::QString) {
        const QString s = v.toString();
        if (s == QStringLiteral("NaN"))
            return std::numeric_limits<double>::quiet_NaN();
        if (s == QStringLiteral("Inf"))
            return std::numeric_limits<double>::infinity();
        if (s == QStringLiteral("-Inf"))
            return -std::numeric_limits<double>::infinity();
    }
    bool ok = false;
    const double d = v.toDouble(&ok);
    return ok ? d : std::numeric_limits<double>::quiet_NaN();
}

} // namespace

bool SqliteReplayReader::open(const QString &path, QString *error) {
    close();
    if (error)
        error->clear();
    m_connectionName = QStringLiteral("fosd.replay.%1").arg(QUuid::createUuid().toString());
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(path);
    m_db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!m_db.open()) {
        if (error)
            *error = m_db.lastError().text();
        close();
        return false;
    }

    m_meta = ReplayMeta();
    m_meta.path = path;
    m_meta.kind = ReplaySourceKind::Interrogator;

    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT key, value FROM session_meta"))) {
        if (error)
            *error = QStringLiteral("SQLite replay missing session_meta table: %1")
                         .arg(q.lastError().text());
        close();
        return false;
    }
    while (q.next()) {
        const QString key = q.value(0).toString();
        const QString value = q.value(1).toString();
        if (key == QStringLiteral("schema_id"))
            m_meta.schemaId = value;
        else if (key == QStringLiteral("session_id"))
            m_meta.sessionId = value;
        else if (key == QStringLiteral("start_utc"))
            m_meta.startUtc = QDateTime::fromString(value, Qt::ISODateWithMs).toUTC();
        else if (key == QStringLiteral("alg"))
            m_meta.algorithmId = value;
    }
    if (m_meta.schemaId != QStringLiteral("fosd.interrogator.v2")) {
        if (error)
            *error = QStringLiteral("Unsupported SQLite schema '%1' (expected fosd.interrogator.v2)")
                         .arg(m_meta.schemaId);
        close();
        return false;
    }

    if (!q.exec(QStringLiteral("PRAGMA table_info(interrogator_frames)"))) {
        if (error)
            *error = q.lastError().text();
        close();
        return false;
    }
    while (q.next()) {
        const QString col = q.value(1).toString();
        if (col == QStringLiteral("id"))
            continue;
        const int idx = m_selectColumns.size();
        m_selectColumns.append(col);
        if (col == QStringLiteral("ts_ms"))
            m_tsCol = idx;
        else if (col == QStringLiteral("source"))
            m_sourceCol = idx;
        else if (col.startsWith(QStringLiteral("wl_"))) {
            m_wlCols.append(idx);
            m_meta.wavelengthLabels.append(col);
        } else if (col.startsWith(QStringLiteral("eps_")))
            m_epsCols.append(idx);
        else if (col.startsWith(QStringLiteral("dof_")))
            m_dofCols.append(idx);
    }
    if (m_tsCol < 0) {
        if (error)
            *error = QStringLiteral("SQLite table interrogator_frames missing ts_ms column");
        close();
        return false;
    }
    m_meta.hasSource = m_sourceCol >= 0;
    m_meta.wavelengthCount = m_wlCols.size();
    m_meta.strainCount = m_epsCols.size();
    m_meta.dofCount = m_dofCols.size();
    m_meta.hasWavelength = !m_wlCols.isEmpty();
    m_meta.hasStrain = !m_epsCols.isEmpty();
    m_meta.hasNodeDof = !m_dofCols.isEmpty();

    if (!q.exec(QStringLiteral("SELECT COUNT(*), MIN(ts_ms), MAX(ts_ms) FROM interrogator_frames")) ||
        !q.next()) {
        if (error)
            *error = q.lastError().text();
        close();
        return false;
    }
    m_meta.frameCount = q.value(0).toLongLong();
    m_firstTsMs = q.value(1).toLongLong();
    const qint64 lastTsMs = q.value(2).toLongLong();
    m_meta.startTimestampMs = m_firstTsMs;
    m_meta.durationMs = std::max<qint64>(0, lastTsMs - m_firstTsMs);
    if (m_meta.frameCount <= 0) {
        if (error)
            *error = QStringLiteral("SQLite replay database contains no frames");
        close();
        return false;
    }
    return true;
}

void SqliteReplayReader::close() {
    m_page.clear();
    m_pageStart = -1;
    m_selectColumns.clear();
    m_tsCol = -1;
    m_sourceCol = -1;
    m_wlCols.clear();
    m_epsCols.clear();
    m_dofCols.clear();
    m_firstTsMs = 0;
    m_meta = ReplayMeta();
    if (!m_connectionName.isEmpty()) {
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        m_connectionName.clear();
    }
}

bool SqliteReplayReader::loadPage(qint64 startIndex, QString *error) {
    QStringList quoted;
    quoted.reserve(m_selectColumns.size());
    for (const auto &c : m_selectColumns)
        quoted.append(QStringLiteral("\"%1\"").arg(c));
    QSqlQuery q(m_db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM interrogator_frames ORDER BY id LIMIT ? OFFSET ?")
                       .arg(quoted.join(',')))) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    q.bindValue(0, PageSize);
    q.bindValue(1, startIndex);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    m_page.clear();
    m_pageStart = startIndex;
    qint64 idx = startIndex;
    while (q.next()) {
        ReplayFrame frame;
        frame.index = idx++;
        frame.timestampMs = q.value(m_tsCol).toLongLong();
        if (m_sourceCol >= 0)
            frame.source = q.value(m_sourceCol).toString();
        if (!m_wlCols.isEmpty()) {
            frame.wavelengths.reserve(m_wlCols.size());
            for (int col : m_wlCols)
                frame.wavelengths.append(variantDouble(q.value(col)));
        }
        if (!m_epsCols.isEmpty()) {
            frame.strains.reserve(m_epsCols.size());
            for (int col : m_epsCols)
                frame.strains.append(variantDouble(q.value(col)));
        }
        if (!m_dofCols.isEmpty()) {
            frame.nodeDofs.reserve(m_dofCols.size());
            for (int col : m_dofCols)
                frame.nodeDofs.append(variantDouble(q.value(col)));
        }
        frame.valid = true;
        m_page.append(std::move(frame));
    }
    return true;
}

bool SqliteReplayReader::readFrameAt(qint64 index, ReplayFrame *out, QString *error) {
    if (error)
        error->clear();
    if (!isOpen() || !out || index < 0 || index >= m_meta.frameCount) {
        if (error)
            *error = QStringLiteral("SQLite replay frame index out of range: %1").arg(index);
        return false;
    }
    if (m_pageStart < 0 || index < m_pageStart || index >= m_pageStart + m_page.size()) {
        const qint64 pageBase = (index / PageSize) * PageSize;
        if (!loadPage(pageBase, error))
            return false;
    }
    const int offset = int(index - m_pageStart);
    if (offset < 0 || offset >= m_page.size()) {
        if (error)
            *error = QStringLiteral("SQLite replay page read failed at index %1").arg(index);
        return false;
    }
    *out = m_page[offset];
    return true;
}

qint64 SqliteReplayReader::findIndexByTime(qint64 timestampMs) const {
    if (!isOpen() || m_meta.frameCount <= 0)
        return -1;
    QSqlQuery q(m_db);
    if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM interrogator_frames WHERE ts_ms < ?")))
        return 0;
    q.bindValue(0, timestampMs);
    if (!q.exec() || !q.next())
        return 0;
    return qBound<qint64>(0, q.value(0).toLongLong(), m_meta.frameCount - 1);
}

} // namespace replay
} // namespace fosd
