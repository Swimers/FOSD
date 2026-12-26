#pragma once

#include "storage/formats/ImuFormat.h"
#include "storage/interfaces/IStorageWriter.h"
#include <QMap>
#include <map>
#include <memory>

namespace fosd {
namespace storage {

// Routes asynchronous IMU samples to per-address storage streams without
// cross-address time alignment:
//   - CSV mode: lazy per-address files <base>_0x50.csv, <base>_0x51.csv, ...
//   - SQLite mode: single database file with per-address tables imu_0x50, ...
class ImuAddressRouter {
public:
    void start(const ImuStorageConfig &config, const QString &sessionId, const QDateTime &startUtc,
               WriterFactory &factory);
    bool addSample(const core::ImuQuaternionSample &sample, int batchSize, int *flushedRows,
                   QString *error);
    bool flushAll(int *flushedRows, QString *error);
    void closeAll();
    bool hasPending() const;
    qint64 totalFileBytes() const;

private:
    bool ensureMultiTableDb(QString *error);
    bool flushAddress(quint8 address, int *flushedRows, QString *error);

    ImuStorageConfig m_config;
    QString m_sessionId;
    QDateTime m_startUtc;
    WriterFactory *m_factory = nullptr;
    bool m_started = false;

    std::unique_ptr<IStorageWriter> m_sharedDbOwner;
    IMultiTableStorageWriter *m_multiDb = nullptr;
    std::map<quint8, std::unique_ptr<IStorageWriter>> m_writers;
    QMap<quint8, QVector<StorageRecord>> m_buffers;
    QMap<quint8, QString> m_tableNames;
    QStringList m_openedPaths;
};

} // namespace storage
} // namespace fosd
