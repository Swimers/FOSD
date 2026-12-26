#include "storage/session/StorageSessionBase.h"
#include <QUuid>
#include <utility>

namespace fosd {
namespace storage {

StorageSessionBase::StorageSessionBase(WriterFactory factory, QObject *parent)
    : QObject(parent),
      m_factory(std::move(factory)),
      m_flushTimer(new QTimer(this)),
      m_progressTimer(new QTimer(this)) {
    m_flushTimer->setSingleShot(true);
    m_flushTimer->setInterval(DefaultFlushIntervalMs);
    connect(m_flushTimer, &QTimer::timeout, this, &StorageSessionBase::onFlushTimer);

    m_progressTimer->setSingleShot(true);
    m_progressTimer->setInterval(DefaultProgressIntervalMs);
    connect(m_progressTimer, &QTimer::timeout, this, &StorageSessionBase::publishProgress);
}

void StorageSessionBase::activateSession(const QString &path) {
    m_path = path;
    m_sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_startUtc = QDateTime::currentDateTimeUtc();
    m_writtenRows = 0;
    m_active = true;
    publishProgress();
    emit started(m_sessionId);
}

void StorageSessionBase::deactivateSession() {
    stopTimers();
    closeBackends();
    m_active = false;
    m_sessionId.clear();
    m_startUtc = QDateTime();
    publishProgress();
    emit stopped();
}

void StorageSessionBase::recordWrittenRows(quint64 sourceRevision, int rows) {
    if (rows <= 0)
        return;
    m_writtenRows += quint64(rows);
    if (!m_progressTimer->isActive())
        m_progressTimer->start();
    emit batchWritten(sourceRevision, rows);
}

void StorageSessionBase::scheduleFlushTimer() {
    if (m_active && !m_flushTimer->isActive())
        m_flushTimer->start();
}

void StorageSessionBase::stopTimers() {
    m_flushTimer->stop();
    m_progressTimer->stop();
}

void StorageSessionBase::publishProgress() {
    m_progressTimer->stop();
    emit progressChanged(m_writtenRows, currentFileBytes());
}

void StorageSessionBase::reportError(const QString &operation, const QString &message,
                                     quint64 revision) {
    StorageError error;
    error.operation = operation;
    error.message = message;
    error.path = m_path;
    error.sourceRevision = revision;
    emit errorOccurred(error);
}

void StorageSessionBase::failWrite(const QString &message, quint64 revision) {
    reportError(QStringLiteral("write"), message, revision);
    deactivateSession();
}

void StorageSessionBase::onFlushTimer() {
    if (!m_active)
        return;
    QString error;
    if (!flushBuffers(&error))
        failWrite(error, 0);
}

} // namespace storage
} // namespace fosd
