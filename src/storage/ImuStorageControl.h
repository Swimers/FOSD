#pragma once

#include "core/Datamodel/ImuFrame.h"
#include "storage/interfaces/IStorageWriter.h"
#include "storage/session/ImuAddressRouter.h"
#include "storage/session/StorageSessionBase.h"
#include <QPointer>
#include <QThread>

namespace fosd {
namespace Calculation {
class CalculationControl;
}

namespace storage {
namespace detail {

class ImuStorageWorker final : public StorageSessionBase {
    Q_OBJECT
public:
    explicit ImuStorageWorker(WriterFactory factory, QObject *parent = nullptr);

public slots:
    void start(const fosd::storage::ImuStorageConfig &configuration);
    void stop();
    void flush();
    void writeSample(const fosd::core::ImuQuaternionSample &sample);
    void writeImuFrame(const fosd::core::FrameSnapshotPtr &frame);

protected:
    bool flushBuffers(QString *error) override;
    void closeBackends() override;
    qint64 currentFileBytes() const override;

private:
    ImuAddressRouter m_router;
};

} // namespace detail

// Independent backend facade for IMU recording: stores asynchronous
// timestamp + optional address / quaternion per Modbus address without
// cross-address time alignment.
class ImuStorageControl final : public QObject {
    Q_OBJECT
public:
    ImuStorageControl(QThread &host, WriterFactory factory = WriterFactory(),
                      QObject *parent = nullptr);
    ~ImuStorageControl() override;

public slots:
    void start(const fosd::storage::ImuStorageConfig &configuration);
    void stop();
    void flush();
    void writeSample(const fosd::core::ImuQuaternionSample &sample);
    void writeImuFrame(const fosd::core::FrameSnapshotPtr &frame);

signals:
    void started(const QString &sessionId);
    void stopped();
    void batchWritten(quint64 sourceRevision, int rows);
    void progressChanged(quint64 rows, qint64 fileBytes);
    void errorOccurred(const fosd::storage::StorageError &error);

    void requestStart(const fosd::storage::ImuStorageConfig &configuration);
    void requestStop();
    void requestFlush();
    void requestSample(const fosd::core::ImuQuaternionSample &sample);
    void requestImuFrame(const fosd::core::FrameSnapshotPtr &frame);

private:
    friend class fosd::Calculation::CalculationControl;
    void shutdown();
    QPointer<detail::ImuStorageWorker> m_worker;
};

} // namespace storage
} // namespace fosd
