#pragma once

#include "storage/interfaces/IStorageWriter.h"
#include <QHash>
#include <QSqlDatabase>

namespace fosd {
namespace storage {

class SQLiteWriter final : public IMultiTableStorageWriter {
public:
    ~SQLiteWriter() override {
        close();
    }
    StorageFormat format() const override {
        return StorageFormat::SQLite;
    }

    bool open(const QString &path, const StorageTableSchema &schema, QString *error) override;
    bool write(const QVector<StorageRecord> &records, QString *error) override;
    bool flush(QString *error) override;
    void close() override;
    bool isOpen() const override {
        return m_database.isOpen();
    }
    QString path() const override {
        return m_path;
    }

    bool openDatabase(const QString &path, const QString &schemaId,
                      const QVector<QPair<QString, QString>> &meta, QString *error) override;
    bool ensureTable(const StorageTableSchema &schema, QString *error) override;
    bool writeTable(const QString &tableName, const QVector<StorageRecord> &records,
                    QString *error) override;

private:
    bool configurePragmas(QString *error);
    bool initMetaTable(const QString &schemaId, const QVector<QPair<QString, QString>> &meta,
                       QString *error);
    QSqlDatabase m_database;
    QString m_connectionName;
    QString m_path;
    QString m_defaultTable;
    QHash<QString, StorageTableSchema> m_tables;
};

} // namespace storage
} // namespace fosd
