#pragma once

#include "storage/interfaces/IStorageWriter.h"
#include <QDateTime>
#include <QObject>
#include <QTimer>

namespace fosd {
namespace storage {

// Shared session lifecycle base used by both interrogator and IMU workers:
// manages session UUID, start UTC timestamp, periodic batch flush timer,
// throttled progress reporting (500 ms), written row counter, and fail-fast
// error shutdown.
class StorageSessionBase : public QObject {
    Q_OBJECT
public:
    static constexpr int DefaultBatchSize = 128;
    static constexpr int DefaultFlushIntervalMs = 200;
    static constexpr int DefaultProgressIntervalMs = 500;

    explicit StorageSessionBase(WriterFactory factory, QObject *parent = nullptr);
    ~StorageSessionBase() override = default;

    bool isActive() const {
        return m_active;
    }
    const QString &sessionId() const {
        return m_sessionId;
    }
    const QDateTime &startUtc() const {
        return m_startUtc;
    }
    const QString &activePath() const {
        return m_path;
    }
    quint64 writtenRows() const {
        return m_writtenRows;
    }

signals:
    void started(const QString &sessionId);
    void stopped();
    void batchWritten(quint64 sourceRevision, int rows);
    void progressChanged(quint64 rows, qint64 fileBytes);
    void errorOccurred(const fosd::storage::StorageError &error);

protected:
    WriterFactory &writerFactory() {
        return m_factory;
    }
    void activateSession(const QString &path);
    void deactivateSession();
    void recordWrittenRows(quint64 sourceRevision, int rows);
    void scheduleFlushTimer();
    void stopTimers();
    void publishProgress();
    void reportError(const QString &operation, const QString &message, quint64 revision = 0);
    void failWrite(const QString &message, quint64 revision = 0);

    virtual bool flushBuffers(QString *error) = 0;
    virtual void closeBackends() = 0;
    virtual qint64 currentFileBytes() const = 0;

private:
    void onFlushTimer();

    WriterFactory m_factory;
    bool m_active = false;
    QString m_sessionId;
    QDateTime m_startUtc;
    QString m_path;
    quint64 m_writtenRows = 0;
    QTimer *m_flushTimer = nullptr;
    QTimer *m_progressTimer = nullptr;
};

} // namespace storage
} // namespace fosd
