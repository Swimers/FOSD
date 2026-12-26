#include "storage/writers/SQLiteWriter.h"
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace fosd {
namespace storage {
namespace {

bool isValidIdentifier(const QString &name) {
    if (name.isEmpty())
        return false;
    for (int i = 0; i < name.size(); ++i) {
        const QChar ch = name.at(i);
        const bool ok = ch.isLetterOrNumber() || ch == QLatin1Char('_');
        if (!ok || (i == 0 && ch.isDigit()))
            return false;
    }
    return true;
}

} // namespace

bool SQLiteWriter::configurePragmas(QString *error) {
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("PRAGMA journal_mode=WAL")) ||
        !query.exec(QStringLiteral("PRAGMA synchronous=NORMAL"))) {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    return true;
}

bool SQLiteWriter::initMetaTable(const QString &schemaId,
                                 const QVector<QPair<QString, QString>> &meta, QString *error) {
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table'"))) {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    QSet<QString> existingTables;
    while (query.next())
        existingTables.insert(query.value(0).toString());
    query.finish();

    if (existingTables.contains(QStringLiteral("fosd_records")) &&
        !existingTables.contains(QStringLiteral("session_meta"))) {
        if (error)
            *error = QStringLiteral(
                "Existing SQLite database uses legacy fosd_records schema; choose a new file");
        return false;
    }

    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS session_meta (key TEXT PRIMARY KEY, value TEXT)"))) {
        if (error)
            *error = query.lastError().text();
        return false;
    }

    if (!schemaId.isEmpty()) {
        if (!query.prepare(QStringLiteral("SELECT value FROM session_meta WHERE key='schema_id'")) ||
            !query.exec()) {
            if (error)
                *error = query.lastError().text();
            return false;
        }
        if (query.next()) {
            const QString existingSchema = query.value(0).toString();
            if (existingSchema != schemaId) {
                if (error)
                    *error = QStringLiteral(
                                 "Existing SQLite schema '%1' does not match '%2'; choose a new file")
                                 .arg(existingSchema, schemaId);
                return false;
            }
        } else {
            query.finish();
            if (!query.prepare(QStringLiteral(
                    "INSERT OR REPLACE INTO session_meta (key, value) VALUES (?, ?)"))) {
                if (error)
                    *error = query.lastError().text();
                return false;
            }
            query.bindValue(0, QStringLiteral("schema_id"));
            query.bindValue(1, schemaId);
            if (!query.exec()) {
                if (error)
                    *error = query.lastError().text();
                return false;
            }
        }
    }

    if (!meta.isEmpty()) {
        if (!query.prepare(QStringLiteral(
                "INSERT OR REPLACE INTO session_meta (key, value) VALUES (?, ?)"))) {
            if (error)
                *error = query.lastError().text();
            return false;
        }
        for (const auto &entry : meta) {
            query.bindValue(0, entry.first);
            query.bindValue(1, entry.second);
            if (!query.exec()) {
                if (error)
                    *error = query.lastError().text();
                return false;
            }
        }
    }
    return true;
}

bool SQLiteWriter::openDatabase(const QString &path, const QString &schemaId,
                                const QVector<QPair<QString, QString>> &meta, QString *error) {
    close();
    if (error)
        error->clear();
    if (!prepareOutputPath(path, error))
        return false;
    m_connectionName = QStringLiteral("fosd.storage.%1").arg(QUuid::createUuid().toString());
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setDatabaseName(path);
    m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=3000"));
    if (!m_database.open()) {
        if (error)
            *error = m_database.lastError().text();
        close();
        return false;
    }
    m_path = path;
    if (!configurePragmas(error) || !initMetaTable(schemaId, meta, error)) {
        close();
        return false;
    }
    return true;
}

bool SQLiteWriter::ensureTable(const StorageTableSchema &schema, QString *error) {
    if (!isOpen()) {
        if (error)
            *error = QStringLiteral("SQLite database is not open");
        return false;
    }
    if (!isValidIdentifier(schema.tableName) || schema.columns.isEmpty()) {
        if (error)
            *error = QStringLiteral("Invalid SQLite table name or empty schema: %1")
                         .arg(schema.tableName);
        return false;
    }
    if (m_tables.contains(schema.tableName))
        return true;

    QStringList definitions;
    definitions.append(QStringLiteral("id INTEGER PRIMARY KEY AUTOINCREMENT"));
    for (const auto &col : schema.columns) {
        if (!isValidIdentifier(col.name)) {
            if (error)
                *error = QStringLiteral("Invalid SQLite column name: %1").arg(col.name);
            return false;
        }
        definitions.append(QStringLiteral("\"%1\" %2").arg(col.name, col.sqlType));
    }

    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS \"%1\" (%2)")
                        .arg(schema.tableName, definitions.join(','))) ||
        !query.exec(QStringLiteral("PRAGMA table_info(\"%1\")").arg(schema.tableName))) {
        if (error)
            *error = query.lastError().text();
        return false;
    }

    QStringList actualNames;
    QStringList actualTypes;
    bool pkMatches = true;
    while (query.next()) {
        const bool first = actualNames.isEmpty();
        pkMatches = pkMatches && query.value(5).toInt() == (first ? 1 : 0);
        actualNames.append(query.value(1).toString());
        actualTypes.append(query.value(2).toString().toUpper());
    }
    QStringList expectedNames = schemaColumnNames(schema);
    expectedNames.prepend(QStringLiteral("id"));
    QStringList expectedTypes;
    expectedTypes.append(QStringLiteral("INTEGER"));
    for (const auto &col : schema.columns)
        expectedTypes.append(col.sqlType.toUpper());

    if (!pkMatches || actualNames != expectedNames || actualTypes != expectedTypes) {
        if (error)
            *error = QStringLiteral(
                         "Existing SQLite table '%1' does not match the storage schema")
                         .arg(schema.tableName);
        return false;
    }
    m_tables.insert(schema.tableName, schema);
    return true;
}

bool SQLiteWriter::open(const QString &path, const StorageTableSchema &schema, QString *error) {
    if (!openDatabase(path, schema.schemaId, schema.meta, error))
        return false;
    if (!ensureTable(schema, error)) {
        close();
        return false;
    }
    m_defaultTable = schema.tableName;
    return true;
}

bool SQLiteWriter::writeTable(const QString &tableName, const QVector<StorageRecord> &records,
                              QString *error) {
    if (records.isEmpty())
        return true;
    const auto it = m_tables.constFind(tableName);
    if (it == m_tables.constEnd()) {
        if (error)
            *error = QStringLiteral("SQLite table '%1' is not initialized").arg(tableName);
        return false;
    }
    const auto &schema = it.value();
    const int columnCount = schema.columns.size();
    if (!validateRecords(records, columnCount, error))
        return false;
    if (!isOpen() || !m_database.transaction()) {
        if (error)
            *error = isOpen() ? m_database.lastError().text()
                              : QStringLiteral("SQLite writer is not open");
        return false;
    }

    QStringList quotedCols;
    QStringList placeholders;
    quotedCols.reserve(columnCount);
    placeholders.reserve(columnCount);
    for (const auto &col : schema.columns) {
        quotedCols.append(QStringLiteral("\"%1\"").arg(col.name));
        placeholders.append(QStringLiteral("?"));
    }

    QSqlQuery query(m_database);
    bool success = query.prepare(QStringLiteral("INSERT INTO \"%1\" (%2) VALUES (%3)")
                                     .arg(tableName, quotedCols.join(','), placeholders.join(',')));
    if (success) {
        for (const auto &record : records) {
            for (int i = 0; i < columnCount; ++i)
                query.bindValue(i, record.values[i]);
            if (!query.exec()) {
                success = false;
                break;
            }
        }
    }
    if (!success) {
        if (error)
            *error = query.lastError().text();
        m_database.rollback();
        return false;
    }
    if (!m_database.commit()) {
        if (error)
            *error = m_database.lastError().text();
        m_database.rollback();
        return false;
    }
    return true;
}

bool SQLiteWriter::write(const QVector<StorageRecord> &records, QString *error) {
    return writeTable(m_defaultTable, records, error);
}

bool SQLiteWriter::flush(QString *error) {
    if (error)
        error->clear();
    if (isOpen())
        return true; // Each batch commits atomically in writeTable().
    if (error)
        *error = QStringLiteral("SQLite writer is not open");
    return false;
}

void SQLiteWriter::close() {
    if (m_connectionName.isEmpty())
        return;
    m_tables.clear();
    m_defaultTable.clear();
    m_database.close();
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
    m_connectionName.clear();
    m_path.clear();
}

} // namespace storage
} // namespace fosd
