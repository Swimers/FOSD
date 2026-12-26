#pragma once

#include "storage/interfaces/StorageTypes.h"
#include <QVector>
#include <functional>
#include <memory>

namespace fosd {
namespace storage {

// Single-table writer backend. Constructed, opened, written, flushed and closed
// on the owning worker thread.
class IStorageWriter {
public:
    IStorageWriter() = default;
    IStorageWriter(const IStorageWriter &) = delete;
    IStorageWriter &operator=(const IStorageWriter &) = delete;
    virtual ~IStorageWriter() = default;

    virtual StorageFormat format() const = 0;
    virtual bool open(const QString &path, const StorageTableSchema &schema, QString *error) = 0;
    virtual bool write(const QVector<StorageRecord> &records, QString *error) = 0;
    virtual bool flush(QString *error) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    virtual QString path() const = 0;
};

// Optional extension for backends that store multiple tables in a single file
// (e.g. SQLite storing imu_0x50, imu_0x51, ... inside one database).
class IMultiTableStorageWriter : public IStorageWriter {
public:
    virtual bool openDatabase(const QString &path, const QString &schemaId,
                              const QVector<QPair<QString, QString>> &meta, QString *error) = 0;
    virtual bool ensureTable(const StorageTableSchema &schema, QString *error) = 0;
    virtual bool writeTable(const QString &tableName, const QVector<StorageRecord> &records,
                            QString *error) = 0;
};

using WriterFactory = std::function<std::unique_ptr<IStorageWriter>(StorageFormat)>;

} // namespace storage
} // namespace fosd
