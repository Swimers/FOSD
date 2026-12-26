#include "storage/InterrogatorStorageControl.h"
#include "config/ParameterStore.h"
#include "storage/writers/StorageWriterFactory.h"
#include <QSet>
#include <utility>

namespace fosd {
namespace storage {
namespace {

bool validateInterrogatorConfig(const InterrogatorStorageConfig &config, QString *error) {
    const int flags = int(config.fields);
    if (config.path.trimmed().isEmpty() || (flags & ~SupportedInterrogatorFieldMask) ||
        (config.format != StorageFormat::Csv && config.format != StorageFormat::SQLite) ||
        (config.precision != PrecisionMode::Compact && config.precision != PrecisionMode::Full)) {
        if (error)
            *error = QStringLiteral("A file path, supported format and valid interrogator fields are required");
        return false;
    }
    return true;
}

QStringList buildWavelengthLabels(const core::FrameSnapshotPtr &frame) {
    QStringList labels;
    if (!frame)
        return labels;
    const auto wl = std::dynamic_pointer_cast<const core::WavelengthFrame>(frame->data);
    if (!wl)
        return labels;
    QSet<QString> used;
    labels.reserve(wl->records.size());
    for (int i = 0; i < wl->records.size(); ++i) {
        const auto &sample = wl->records[i];
        QString label = QStringLiteral("wl_c%1s%2").arg(sample.channel).arg(sample.sensor);
        if (used.contains(label))
            label = QStringLiteral("wl_%1").arg(i);
        used.insert(label);
        labels.append(label);
    }
    return labels;
}

} // namespace

namespace detail {

InterrogatorStorageWorker::InterrogatorStorageWorker(WriterFactory factory, QObject *parent)
    : StorageSessionBase(std::move(factory), parent) {
}

void InterrogatorStorageWorker::start(const InterrogatorStorageConfig &configuration) {
    if (isActive()) {
        reportError(QStringLiteral("start"),
                    QStringLiteral("Stop the active interrogator session before reconfiguring"));
        return;
    }
    m_config = configuration;
    QString error;
    if (!validateInterrogatorConfig(configuration, &error)) {
        reportError(QStringLiteral("start"), error);
        return;
    }
    auto writer = writerFactory()(configuration.format);
    if (!writer || writer->format() != configuration.format) {
        reportError(QStringLiteral("start"),
                    QStringLiteral("Writer factory returned no matching interrogator backend"));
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
    m_writer = std::move(writer);
    m_schemaLocked = false;
    m_layout = InterrogatorRowLayout();
    m_layout.fields = configuration.fields;
    m_layout.precision = configuration.precision;
    m_buffer.clear();
    m_lastRevision = 0;
    m_assembler.reset(configuration.fields);
    activateSession(configuration.path);
}

void InterrogatorStorageWorker::stop() {
    if (!isActive())
        return;
    const auto remaining = m_assembler.drainAll();
    if (!remaining.isEmpty())
        handleReadyRows(remaining, true);
    if (!isActive())
        return;
    QString error;
    if (!flushBuffers(&error))
        reportError(QStringLiteral("flush"), error);
    deactivateSession();
}

void InterrogatorStorageWorker::flush() {
    if (!isActive())
        return;
    QString error;
    if (!flushBuffers(&error))
        failWrite(error, m_lastRevision);
}

void InterrogatorStorageWorker::writeWavelengthFrame(const core::FrameSnapshotPtr &frame) {
    if (!isActive())
        return;
    const auto ready = m_assembler.addWavelengthFrame(frame, startUtc());
    if (!ready.isEmpty())
        handleReadyRows(ready, false);
}

void InterrogatorStorageWorker::writeCalibratedData(const core::CalibratedDataPtr &data) {
    if (!isActive())
        return;
    const auto ready = m_assembler.addCalibratedData(data, startUtc());
    if (!ready.isEmpty())
        handleReadyRows(ready, false);
}

void InterrogatorStorageWorker::writeResult(const core::CalculationResultPtr &result) {
    if (!isActive())
        return;
    const auto ready = m_assembler.addResult(result, startUtc());
    if (!ready.isEmpty())
        handleReadyRows(ready, false);
}

bool InterrogatorStorageWorker::lockSchemaFromRow(const InterrogatorRowData &row, QString *error) {
    const auto srcFrame = row.frame ? row.frame
                                    : (row.calibrated ? row.calibrated->sourceFrame
                                                      : (row.result ? row.result->sourceFrame : nullptr));
    if (m_layout.fields.testFlag(InterrogatorField::Wavelength)) {
        const auto wl = srcFrame
                            ? std::dynamic_pointer_cast<const core::WavelengthFrame>(srcFrame->data)
                            : nullptr;
        if (wl) {
            m_layout.wavelengthCount = wl->records.size();
            m_layout.wavelengthLabels = buildWavelengthLabels(srcFrame);
        }
    }
    if (m_layout.fields.testFlag(InterrogatorField::Strain) && row.calibrated) {
        const auto &strains = !row.calibrated->selectedStrains.isEmpty()
                                  ? row.calibrated->selectedStrains
                                  : row.calibrated->calibratedStrains;
        m_layout.strainCount = strains.size();
    }
    if (m_layout.fields.testFlag(InterrogatorField::NodeDof) && row.result) {
        m_layout.dofCount = row.result->nodeDofs.size();
        m_layout.algorithmId = row.result->algorithmId;
    }

    const StorageTableSchema schema = buildInterrogatorSchema(sessionId(), startUtc(), m_layout);
    if (!m_writer->open(m_config.path, schema, error))
        return false;
    m_schemaLocked = true;
    return true;
}

bool InterrogatorStorageWorker::handleReadyRows(const QVector<InterrogatorRowData> &rows,
                                                bool allowPartialSchemaLock) {
    QString error;
    for (const auto &row : rows) {
        if (!m_schemaLocked) {
            if (!allowPartialSchemaLock && !m_assembler.isComplete(row))
                continue;
            if (!lockSchemaFromRow(row, &error)) {
                failWrite(error, row.frame ? row.frame->revision : 0);
                return false;
            }
        }
        StorageRecord record;
        if (!formatInterrogatorRow(m_layout, row, &record, &error)) {
            const auto src = row.frame ? row.frame
                                       : (row.calibrated ? row.calibrated->sourceFrame
                                                         : (row.result ? row.result->sourceFrame : nullptr));
            failWrite(error, src ? src->revision : 0);
            return false;
        }
        if (row.frame)
            m_lastRevision = row.frame->revision;
        else if (row.calibrated && row.calibrated->sourceFrame)
            m_lastRevision = row.calibrated->sourceFrame->revision;
        else if (row.result && row.result->sourceFrame)
            m_lastRevision = row.result->sourceFrame->revision;
        m_buffer.append(std::move(record));
        if (m_buffer.size() >= DefaultBatchSize) {
            if (!flushBuffers(&error)) {
                failWrite(error, m_lastRevision);
                return false;
            }
        } else {
            scheduleFlushTimer();
        }
    }
    return true;
}

bool InterrogatorStorageWorker::flushBuffers(QString *error) {
    if (error)
        error->clear();
    if (!m_writer || !m_writer->isOpen())
        return true;
    if (!m_buffer.isEmpty()) {
        const QVector<StorageRecord> batch = std::move(m_buffer);
        m_buffer.clear();
        if (!m_writer->write(batch, error))
            return false;
        recordWrittenRows(m_lastRevision, batch.size());
    }
    return m_writer->flush(error);
}

void InterrogatorStorageWorker::closeBackends() {
    m_buffer.clear();
    m_assembler.reset(InterrogatorFields());
    m_schemaLocked = false;
    if (m_writer) {
        m_writer->close();
        m_writer.reset();
    }
}

qint64 InterrogatorStorageWorker::currentFileBytes() const {
    return fileSizeWithWal(m_config.path);
}

} // namespace detail

InterrogatorStorageControl::InterrogatorStorageControl(QThread &host, WriterFactory factory,
                                                       QObject *parent)
    : QObject(parent),
      m_worker(new detail::InterrogatorStorageWorker(
          factory ? std::move(factory) : WriterFactory(createStorageWriter))) {
    qRegisterMetaType<InterrogatorStorageConfig>("fosd::storage::InterrogatorStorageConfig");
    qRegisterMetaType<StorageError>("fosd::storage::StorageError");
    qRegisterMetaType<core::FrameSnapshotPtr>("fosd::core::FrameSnapshotPtr");
    qRegisterMetaType<core::CalibratedDataPtr>("fosd::core::CalibratedDataPtr");
    qRegisterMetaType<core::CalculationResultPtr>("fosd::core::CalculationResultPtr");

    m_worker->moveToThread(&host);
    connect(&host, &QThread::finished, m_worker.data(), &QObject::deleteLater);

    connect(this, &InterrogatorStorageControl::requestStart, m_worker.data(),
            &detail::InterrogatorStorageWorker::start, Qt::QueuedConnection);
    connect(this, &InterrogatorStorageControl::requestStop, m_worker.data(),
            &detail::InterrogatorStorageWorker::stop, Qt::QueuedConnection);
    connect(this, &InterrogatorStorageControl::requestFlush, m_worker.data(),
            &detail::InterrogatorStorageWorker::flush, Qt::QueuedConnection);
    connect(this, &InterrogatorStorageControl::requestWavelength, m_worker.data(),
            &detail::InterrogatorStorageWorker::writeWavelengthFrame, Qt::QueuedConnection);

    connect(m_worker.data(), &StorageSessionBase::started, this,
            &InterrogatorStorageControl::started);
    connect(m_worker.data(), &StorageSessionBase::stopped, this,
            &InterrogatorStorageControl::stopped);
    connect(m_worker.data(), &StorageSessionBase::batchWritten, this,
            &InterrogatorStorageControl::batchWritten);
    connect(m_worker.data(), &StorageSessionBase::progressChanged, this,
            &InterrogatorStorageControl::progressChanged);
    connect(m_worker.data(), &StorageSessionBase::errorOccurred, this,
            &InterrogatorStorageControl::errorOccurred);
}

InterrogatorStorageControl::~InterrogatorStorageControl() {
    shutdown();
}

void InterrogatorStorageControl::shutdown() {
    if (!m_worker || !m_worker->thread()->isRunning())
        return;
    if (QThread::currentThread() == m_worker->thread())
        m_worker->stop();
    else
        QMetaObject::invokeMethod(m_worker.data(), "stop", Qt::BlockingQueuedConnection);
}

void InterrogatorStorageControl::start(const InterrogatorStorageConfig &configuration) {
    emit requestStart(configuration);
}

void InterrogatorStorageControl::stop() {
    emit requestStop();
}

void InterrogatorStorageControl::flush() {
    emit requestFlush();
}

void InterrogatorStorageControl::writeWavelengthFrame(const core::FrameSnapshotPtr &frame) {
    emit requestWavelength(frame);
}

} // namespace storage
} // namespace fosd
