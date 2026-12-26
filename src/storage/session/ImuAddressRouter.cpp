#include "storage/session/ImuAddressRouter.h"
#include <QSet>

namespace fosd {
namespace storage {

void ImuAddressRouter::start(const ImuStorageConfig &config, const QString &sessionId,
                             const QDateTime &startUtc, WriterFactory &factory) {
    closeAll();
    m_config = config;
    m_sessionId = sessionId;
    m_startUtc = startUtc;
    m_factory = &factory;
    m_started = true;
}

bool ImuAddressRouter::ensureMultiTableDb(QString *error) {
    if (m_sharedDbOwner)
        return true;
    auto writer = (*m_factory)(m_config.format);
    if (!writer || writer->format() != m_config.format) {
        if (error)
            *error = QStringLiteral("Writer factory returned no matching IMU backend");
        return false;
    }
    auto *multi = dynamic_cast<IMultiTableStorageWriter *>(writer.get());
    if (!multi) {
        // Fallback: non-multi-table custom mock writer uses per-address files.
        return true;
    }
    QVector<QPair<QString, QString>> meta = {
        {QStringLiteral("session_id"), m_sessionId},
        {QStringLiteral("start_utc"), m_startUtc.toUTC().toString(Qt::ISODateWithMs)},
        {QStringLiteral("fields"), QString::number(int(m_config.fields))},
        {QStringLiteral("precision"), m_config.precision == PrecisionMode::Full
                                          ? QStringLiteral("full")
                                          : QStringLiteral("compact")},
    };
    if (!multi->openDatabase(m_config.path, QString::fromLatin1(ImuSchemaId), meta, error))
        return false;
    m_openedPaths.append(m_config.path);
    m_multiDb = multi;
    m_sharedDbOwner = std::move(writer);
    return true;
}

bool ImuAddressRouter::addSample(const core::ImuQuaternionSample &sample, int batchSize,
                                 int *flushedRows, QString *error) {
    if (flushedRows)
        *flushedRows = 0;
    if (!m_started) {
        if (error)
            *error = QStringLiteral("IMU router is not active");
        return false;
    }
    StorageRecord row;
    if (!formatImuRow(sample, m_config.fields, &row, error))
        return false;
    auto &buf = m_buffers[sample.address];
    buf.append(std::move(row));
    if (buf.size() >= batchSize)
        return flushAddress(sample.address, flushedRows, error);
    return true;
}

bool ImuAddressRouter::flushAddress(quint8 address, int *flushedRows, QString *error) {
    auto it = m_buffers.find(address);
    if (it == m_buffers.end() || it.value().isEmpty())
        return true;

    const StorageTableSchema schema = buildImuSchema(m_sessionId, m_startUtc, m_config, address);
    const QVector<StorageRecord> batch = std::move(it.value());
    it.value().clear();

    if (m_config.format == StorageFormat::SQLite) {
        if (!ensureMultiTableDb(error))
            return false;
        if (m_multiDb) {
            if (!m_tableNames.contains(address)) {
                if (!m_multiDb->ensureTable(schema, error))
                    return false;
                m_tableNames.insert(address, schema.tableName);
            }
            if (!m_multiDb->writeTable(m_tableNames.value(address), batch, error))
                return false;
            if (flushedRows)
                *flushedRows += batch.size();
            return true;
        }
    }

    auto &writer = m_writers[address];
    if (!writer) {
        writer = (*m_factory)(m_config.format);
        if (!writer || writer->format() != m_config.format) {
            if (error)
                *error = QStringLiteral("Writer factory returned no matching IMU backend");
            return false;
        }
        const QString addrPath = deriveImuAddressPath(m_config.path, address);
        if (!writer->open(addrPath, schema, error)) {
            writer.reset();
            return false;
        }
        m_openedPaths.append(addrPath);
    }
    if (!writer->write(batch, error))
        return false;
    if (flushedRows)
        *flushedRows += batch.size();
    return true;
}

bool ImuAddressRouter::flushAll(int *flushedRows, QString *error) {
    if (flushedRows)
        *flushedRows = 0;
    const auto addresses = m_buffers.keys();
    for (quint8 addr : addresses) {
        int count = 0;
        if (!flushAddress(addr, &count, error))
            return false;
        if (flushedRows)
            *flushedRows += count;
    }
    if (m_multiDb && !m_multiDb->flush(error))
        return false;
    for (auto it = m_writers.begin(); it != m_writers.end(); ++it) {
        if (it->second && !it->second->flush(error))
            return false;
    }
    return true;
}

void ImuAddressRouter::closeAll() {
    m_buffers.clear();
    m_tableNames.clear();
    for (auto it = m_writers.begin(); it != m_writers.end(); ++it) {
        if (it->second)
            it->second->close();
    }
    m_writers.clear();
    if (m_sharedDbOwner) {
        m_sharedDbOwner->close();
        m_sharedDbOwner.reset();
    }
    m_multiDb = nullptr;
    m_openedPaths.clear();
    m_factory = nullptr;
    m_started = false;
}

bool ImuAddressRouter::hasPending() const {
    for (auto it = m_buffers.constBegin(); it != m_buffers.constEnd(); ++it) {
        if (!it.value().isEmpty())
            return true;
    }
    return false;
}

qint64 ImuAddressRouter::totalFileBytes() const {
    if (m_openedPaths.isEmpty())
        return -1;
    qint64 total = 0;
    bool any = false;
    for (const auto &path : m_openedPaths) {
        const qint64 sz = fileSizeWithWal(path);
        if (sz >= 0) {
            total += sz;
            any = true;
        }
    }
    return any ? total : -1;
}

} // namespace storage
} // namespace fosd
