#pragma once

#include "storage/formats/InterrogatorFormat.h"
#include "storage/interfaces/IStorageWriter.h"
#include "storage/session/InterrogatorFrameAssembler.h"
#include "storage/session/StorageSessionBase.h"
#include <QPointer>
#include <QThread>

namespace fosd {
namespace Calculation {
class CalculationControl;
}

namespace storage {
namespace detail {

class InterrogatorStorageWorker final : public StorageSessionBase {
    Q_OBJECT
public:
    explicit InterrogatorStorageWorker(WriterFactory factory, QObject *parent = nullptr);

public slots:
    void start(const fosd::storage::InterrogatorStorageConfig &configuration);
    void stop();
    void flush();
    void writeWavelengthFrame(const fosd::core::FrameSnapshotPtr &frame);
    void writeCalibratedData(const fosd::core::CalibratedDataPtr &data);
    // Called directly on the calculation thread. Only the DOF payload may be queued.
    void writeResult(const fosd::core::CalculationResultPtr &result);

protected:
    bool flushBuffers(QString *error) override;
    void closeBackends() override;
    qint64 currentFileBytes() const override;

private:
    bool handleReadyRows(const QVector<InterrogatorRowData> &rows, bool allowPartialSchemaLock);
    bool lockSchemaFromRow(const InterrogatorRowData &row, QString *error);

    InterrogatorStorageConfig m_config;
    InterrogatorFrameAssembler m_assembler;
    InterrogatorRowLayout m_layout;
    bool m_schemaLocked = false;
    std::unique_ptr<IStorageWriter> m_writer;
    QVector<StorageRecord> m_buffer;
    quint64 m_lastRevision = 0;
};

} // namespace detail

// Independent backend facade for interrogator recording (timestamp + optional
// source / wavelength frame / strain frame / node DOF frame, 1 frame = 1 row).
// Hosts its worker on the supplied QThread without spawning its own thread.
class InterrogatorStorageControl final : public QObject {
    Q_OBJECT
public:
    InterrogatorStorageControl(QThread &host, WriterFactory factory = WriterFactory(),
                               QObject *parent = nullptr);
    ~InterrogatorStorageControl() override;

public slots:
    void start(const fosd::storage::InterrogatorStorageConfig &configuration);
    void stop();
    void flush();
    void writeWavelengthFrame(const fosd::core::FrameSnapshotPtr &frame);

signals:
    void started(const QString &sessionId);
    void stopped();
    void batchWritten(quint64 sourceRevision, int rows);
    void progressChanged(quint64 rows, qint64 fileBytes);
    void errorOccurred(const fosd::storage::StorageError &error);

    void requestStart(const fosd::storage::InterrogatorStorageConfig &configuration);
    void requestStop();
    void requestFlush();
    void requestWavelength(const fosd::core::FrameSnapshotPtr &frame);

private:
    friend class fosd::Calculation::CalculationControl;
    void shutdown();
    QPointer<detail::InterrogatorStorageWorker> m_worker;
};

} // namespace storage
} // namespace fosd
