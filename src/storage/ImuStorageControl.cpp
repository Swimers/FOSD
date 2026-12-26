#include "storage/ImuStorageControl.h"
#include "config/ParameterStore.h"
#include "storage/writers/StorageWriterFactory.h"
#include <utility>

namespace fosd {
namespace storage {
namespace {

bool validateImuConfig(const ImuStorageConfig &config, QString *error) {
    const int flags = int(config.fields);
    if (config.path.trimmed().isEmpty() || (flags & ~SupportedImuFieldMask) ||
        (config.format != StorageFormat::Csv && config.format != StorageFormat::SQLite) ||
        (config.precision != PrecisionMode::Compact && config.precision != PrecisionMode::Full)) {
        if (error)
            *error = QStringLiteral("A file path, supported format and valid IMU fields are required");
        return false;
    }
    return true;
}

} // namespace

namespace detail {

ImuStorageWorker::ImuStorageWorker(WriterFactory factory, QObject *parent)
    : StorageSessionBase(std::move(factory), parent) {
}

void ImuStorageWorker::start(const ImuStorageConfig &configuration) {
    if (isActive()) {
        reportError(QStringLiteral("start"),
                    QStringLiteral("Stop the active IMU session before reconfiguring"));
        return;
    }
    QString error;
    if (!validateImuConfig(configuration, &error)) {
        reportError(QStringLiteral("start"), error);
        return;
    }
    if (!prepareOutputPath(configuration.path, &error)) {
        reportError(QStringLiteral("open"), error);
        return;
    }
    if (!config::ParameterStore().write(configuration, true, &error)) {
        reportError(QStringLiteral("configuration"), error);
        return;
    }
    activateSession(configuration.path);
    m_router.start(configuration, sessionId(), startUtc(), writerFactory());
}

void ImuStorageWorker::stop() {
    if (!isActive())
        return;
    QString error;
    if (!flushBuffers(&error))
        reportError(QStringLiteral("flush"), error);
    deactivateSession();
}

void ImuStorageWorker::flush() {
    if (!isActive())
        return;
    QString error;
    if (!flushBuffers(&error))
        failWrite(error, 0);
}

void ImuStorageWorker::writeSample(const core::ImuQuaternionSample &sample) {
    if (!isActive())
        return;
    int flushed = 0;
    QString error;
    if (!m_router.addSample(sample, DefaultBatchSize, &flushed, &error)) {
        failWrite(error, 0);
        return;
    }
    if (flushed > 0)
        recordWrittenRows(0, flushed);
    if (m_router.hasPending())
        scheduleFlushTimer();
}

void ImuStorageWorker::writeImuFrame(const core::FrameSnapshotPtr &frame) {
    if (!isActive() || !frame)
        return;
    const auto imu = std::dynamic_pointer_cast<const core::ImuFrame>(frame->data);
    if (!imu)
        return;
    for (int i = 0; i < core::ImuCount; ++i) {
        if (!isActive())
            break;
        const auto &sample = imu->samples[i];
        if (!sample.receivedAtUtc.isValid())
            continue;
        writeSample(sample);
    }
}

bool ImuStorageWorker::flushBuffers(QString *error) {
    int flushed = 0;
    if (!m_router.flushAll(&flushed, error))
        return false;
    if (flushed > 0)
        recordWrittenRows(0, flushed);
    return true;
}

void ImuStorageWorker::closeBackends() {
    m_router.closeAll();
}

qint64 ImuStorageWorker::currentFileBytes() const {
    return m_router.totalFileBytes();
}

} // namespace detail

ImuStorageControl::ImuStorageControl(QThread &host, WriterFactory factory, QObject *parent)
    : QObject(parent),
      m_worker(new detail::ImuStorageWorker(
          factory ? std::move(factory) : WriterFactory(createStorageWriter))) {
    qRegisterMetaType<ImuStorageConfig>("fosd::storage::ImuStorageConfig");
    qRegisterMetaType<StorageError>("fosd::storage::StorageError");
    qRegisterMetaType<core::ImuQuaternionSample>("fosd::core::ImuQuaternionSample");
    qRegisterMetaType<core::FrameSnapshotPtr>("fosd::core::FrameSnapshotPtr");

    m_worker->moveToThread(&host);
    connect(&host, &QThread::finished, m_worker.data(), &QObject::deleteLater);

    connect(this, &ImuStorageControl::requestStart, m_worker.data(),
            &detail::ImuStorageWorker::start, Qt::QueuedConnection);
    connect(this, &ImuStorageControl::requestStop, m_worker.data(),
            &detail::ImuStorageWorker::stop, Qt::QueuedConnection);
    connect(this, &ImuStorageControl::requestFlush, m_worker.data(),
            &detail::ImuStorageWorker::flush, Qt::QueuedConnection);
    connect(this, &ImuStorageControl::requestSample, m_worker.data(),
            &detail::ImuStorageWorker::writeSample, Qt::QueuedConnection);
    connect(this, &ImuStorageControl::requestImuFrame, m_worker.data(),
            &detail::ImuStorageWorker::writeImuFrame, Qt::QueuedConnection);

    connect(m_worker.data(), &StorageSessionBase::started, this, &ImuStorageControl::started);
    connect(m_worker.data(), &StorageSessionBase::stopped, this, &ImuStorageControl::stopped);
    connect(m_worker.data(), &StorageSessionBase::batchWritten, this,
            &ImuStorageControl::batchWritten);
    connect(m_worker.data(), &StorageSessionBase::progressChanged, this,
            &ImuStorageControl::progressChanged);
    connect(m_worker.data(), &StorageSessionBase::errorOccurred, this,
            &ImuStorageControl::errorOccurred);
}

ImuStorageControl::~ImuStorageControl() {
    shutdown();
}

void ImuStorageControl::shutdown() {
    if (!m_worker || !m_worker->thread()->isRunning())
        return;
    if (QThread::currentThread() == m_worker->thread())
        m_worker->stop();
    else
        QMetaObject::invokeMethod(m_worker.data(), "stop", Qt::BlockingQueuedConnection);
}

void ImuStorageControl::start(const ImuStorageConfig &configuration) {
    emit requestStart(configuration);
}

void ImuStorageControl::stop() {
    emit requestStop();
}

void ImuStorageControl::flush() {
    emit requestFlush();
}

void ImuStorageControl::writeSample(const core::ImuQuaternionSample &sample) {
    emit requestSample(sample);
}

void ImuStorageControl::writeImuFrame(const core::FrameSnapshotPtr &frame) {
    emit requestImuFrame(frame);
}

} // namespace storage
} // namespace fosd
