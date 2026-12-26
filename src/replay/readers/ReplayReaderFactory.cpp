#include "replay/readers/ReplayReaderFactory.h"
#include "replay/readers/CsvReplayReader.h"
#include "replay/readers/ImuReplayReader.h"
#include "replay/readers/SqliteReplayReader.h"
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>

namespace fosd {
namespace replay {
namespace {

QString detectCsvSchemaId(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray line = file.readLine().trimmed();
    if (!line.startsWith('#'))
        return {};
    const auto tokens = line.split(' ');
    for (const auto &tok : tokens) {
        if (tok.startsWith("schema="))
            return QString::fromUtf8(tok.mid(7));
    }
    return {};
}

QString detectSqliteSchemaId(const QString &path) {
    const QString conn = QStringLiteral("fosd.replay.probe.%1").arg(QUuid::createUuid().toString());
    QString schemaId;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT value FROM session_meta WHERE key='schema_id'")) &&
                q.next()) {
                schemaId = q.value(0).toString();
            }
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return schemaId;
}

} // namespace

std::unique_ptr<IReplayReader> createReplayReader(const QString &path, QString *error) {
    if (error)
        error->clear();
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    if (suffix == QStringLiteral("csv")) {
        const QString schemaId = detectCsvSchemaId(path);
        if (schemaId == QStringLiteral("fosd.imu.v2"))
            return std::unique_ptr<IReplayReader>(new ImuReplayReader);
        if (schemaId == QStringLiteral("fosd.interrogator.v2"))
            return std::unique_ptr<IReplayReader>(new CsvReplayReader);
        // Also allow selecting base "imu.csv" when sibling "imu_0x50.csv" exists.
        if (!info.exists() && ImuReplayReader::hasSiblingCsvFiles(path))
            return std::unique_ptr<IReplayReader>(new ImuReplayReader);
        if (error)
            *error = QStringLiteral("Unsupported or unrecognized CSV replay schema: '%1'").arg(schemaId);
        return {};
    }
    if (suffix == QStringLiteral("sqlite") || suffix == QStringLiteral("db")) {
        const QString schemaId = detectSqliteSchemaId(path);
        if (schemaId == QStringLiteral("fosd.imu.v2"))
            return std::unique_ptr<IReplayReader>(new ImuReplayReader);
        if (schemaId == QStringLiteral("fosd.interrogator.v2"))
            return std::unique_ptr<IReplayReader>(new SqliteReplayReader);
        if (error)
            *error = QStringLiteral("Unsupported or unrecognized SQLite replay schema: '%1'")
                         .arg(schemaId);
        return {};
    }
    if (error)
        *error = QStringLiteral("Unsupported replay file extension: .%1 (expected .csv/.sqlite/.db)")
                     .arg(suffix);
    return {};
}

} // namespace replay
} // namespace fosd
