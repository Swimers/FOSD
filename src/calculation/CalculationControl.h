#pragma once
#include "config/interfaces/CoreParameters.h"
#include "calculation/interfaces/IFrameIFE.h"
#include "fbg/YzxFiveIFE.h"
#include "imu/ImuBSplineIFE.h"
#include "imu/ImuMembraneIFE.h"
#include "calculation/calibration/StrainCalibration.h"
#include "core/repositories/CalculationRepository.h"
#include "core/repositories/FrameRepository.h"
#include "storage/InterrogatorStorageControl.h"
#include "storage/ImuStorageControl.h"
#include <QObject>
#include <QThread>
#include <atomic>
#include <functional>

namespace fosd {
namespace Calculation {


struct CalculationError {
    QString operation;
    QString message;
    quint64 sourceRevision = 0;
};
using IFEFactory = std::function<std::unique_ptr<IFrameIFE>()>;
enum class ReconstructionMethod {
    HyyIfe,
    Wing3FbgIfe,
    ImuBSpline,
    ImuBSplineSurface,
    ImuLagrange1m,
    ImuQ81m,
    ModelPreview,
    YzxFiveIfe
};

inline bool isFbgMethod(ReconstructionMethod method) {
    return method == ReconstructionMethod::HyyIfe || method == ReconstructionMethod::Wing3FbgIfe ||
           method == ReconstructionMethod::YzxFiveIfe;
}

inline int fbgSensorCount(ReconstructionMethod method) {
    switch (method) {
    case ReconstructionMethod::HyyIfe: return 12;
    case ReconstructionMethod::Wing3FbgIfe: return 3;
    case ReconstructionMethod::YzxFiveIfe: return 30;
    default: return 0;
    }
}

inline bool isImuMembraneMethod(ReconstructionMethod method) {
    return method == ReconstructionMethod::ImuLagrange1m ||
           method == ReconstructionMethod::ImuQ81m;
}

inline bool isImuDisplacementMethod(ReconstructionMethod method) {
    return method == ReconstructionMethod::ImuBSpline || isImuMembraneMethod(method);
}

inline bool isImuMethod(ReconstructionMethod method) {
    return isImuDisplacementMethod(method) ||
           method == ReconstructionMethod::ImuBSplineSurface;
}

inline ImuMountingScheme imuSchemeForMethod(ReconstructionMethod method) {
    return isImuMembraneMethod(method) ? ImuMountingScheme::Membrane1000x1000
                                       : ImuMountingScheme::BSpline800x400;
}

inline QString algorithmIdForMethod(ReconstructionMethod method) {
    switch (method) {
    case ReconstructionMethod::HyyIfe: return QStringLiteral("HYY.IFE");
    case ReconstructionMethod::Wing3FbgIfe: return QStringLiteral("FBG.Wing3");
    case ReconstructionMethod::YzxFiveIfe: return QStringLiteral("YZX.Five.IFE");
    case ReconstructionMethod::ImuBSpline: return QStringLiteral("IMU.BSpline");
    case ReconstructionMethod::ImuBSplineSurface: return QStringLiteral("IMU.BSpline.Surface");
    case ReconstructionMethod::ImuLagrange1m: return QStringLiteral("IMU.Lagrange1m");
    case ReconstructionMethod::ImuQ81m: return QStringLiteral("IMU.Q81m");
    case ReconstructionMethod::ModelPreview: return QString();
    }
    return QString();
}

namespace detail {
class CalculationWorker final : public QObject {
    Q_OBJECT
public:
    CalculationWorker(core::FrameRepositoryPtr input,
                      std::shared_ptr<core::CalculationRepository> output, IFEFactory factory,
                      core::FrameRepositoryPtr imuInput);
    quint64 selectReconstructionMethod(ReconstructionMethod method);
    int methodCode() const { return m_methodCode.load(std::memory_order_relaxed); }
    quint64 setYzxProfile(std::shared_ptr<const YzxFiveIFE> algorithm, const Strain &reference);
public slots:
    void initialize();
    void shutdown();
    void setRunning(bool enabled);
    void setGpuDeformation(bool enabled);
    void configure(const fosd::Calculation::CalculationConfiguration &configuration);
    void setImuMountingOrder(const fosd::Calculation::ImuMountingOrder &order);
    void setImuReference(const fosd::core::FrameSnapshotPtr &snapshot);
    void setModel(const fosd::core::ModelData &model);
    void clearModel();
    void setExternalPoints(const fosd::core::PointMap &points);
    void processFrame(const fosd::core::FrameSnapshotPtr &snapshot);
    void processReplayFrame(const fosd::core::FrameSnapshotPtr &snapshot);
    void processReplayStrain(const fosd::core::FrameSnapshotPtr &sourceFrame,
                             const QVector<double> &strain);
    void processReplayDofs(const fosd::core::FrameSnapshotPtr &sourceFrame,
                           const QString &algorithmId, const QVector<double> &dofs);
private slots:
    void pollLatest();
signals:
    void calibratedReady(const fosd::core::CalibratedDataPtr &data);
    void resultReady(const fosd::core::CalculationResultPtr &result);
    void liveCalibratedReady(const fosd::core::CalibratedDataPtr &data);
    void liveResultReady(const fosd::core::CalculationResultPtr &result);
    void errorOccurred(const fosd::Calculation::CalculationError &error);
    void modelAccepted(quint64 revision);
    void configurationAccepted(quint64 revision);
    void imuMountingOrderAvailable(const fosd::Calculation::ImuMountingOrder &order);
    void imuMountingOrderAccepted(quint64 revision, bool changed);

private:
    void refreshCompiledWeights();
    void processFrameInternal(const core::FrameSnapshotPtr &snapshot, bool isReplay);
    void publishResult(const core::FrameSnapshotPtr &snapshot, const IFrameIFE &algorithm,
                       const NodeDofs &dofs, const Strain &strains = {}, bool isReplay = false);
    void publishSurfaceResult(const core::FrameSnapshotPtr &snapshot, const core::ImuFrame &frame,
                              bool isReplay = false);
    void publishSurfaceHeights(const core::FrameSnapshotPtr &snapshot,
                               const QVector<double> &heights, bool isReplay);
    const IFrameIFE *resolveReplayAlgorithm(const QString &algorithmId, bool allowCreate);
    void reportError(const QString &operation, const QString &message, quint64 revision = 0);
    core::FrameRepositoryPtr m_input;
    core::FrameRepositoryPtr m_imuInput;
    std::shared_ptr<core::CalculationRepository> m_output;
    IFEFactory m_factory;
    std::unique_ptr<IFrameIFE> m_algorithm;
    const IFrameIFE *fbgAlgorithm() const;
    std::unique_ptr<IFrameIFE> m_wing3Algorithm;
    std::shared_ptr<const YzxFiveIFE> m_yzx;
    Strain m_yzxReference;
    std::unique_ptr<ImuBSplineIFE> m_imuDisplacementAlgorithm;
    std::unique_ptr<ImuMembraneIFE> m_imuMembraneAlgorithm;
    std::unique_ptr<IFrameIFE> m_replayAlgorithmCache;
    QString m_replayAlgorithmCacheId;
    ImuMountingOrder m_imuMountingOrder;
    std::atomic<int> m_methodCode{int(ReconstructionMethod::HyyIfe)};
    ReconstructionMethod m_method = ReconstructionMethod::HyyIfe;
    StrainCalibration *m_calibration = nullptr;
    core::ModelDataPtr m_model;
    core::CompiledDeformationModelPtr m_compiledWeights;
    bool m_gpuDeformationEnabled = false;
    core::PointMap m_externalPoints;
    core::FrameSnapshotPtr m_seenFrame;
    quint64 m_modelRevision = 0;
    quint64 m_configurationRevision = 0;
    bool m_stopping = false;
    bool m_yzxCalibrationConfigured = false;
    bool m_running = true;
    bool m_imuMountingOrderReady = false;
};
} // namespace detail

class CalculationControl final : public QObject {
    Q_OBJECT
public:
    explicit CalculationControl(QObject *parent = nullptr);
    // Polls the latest input every 10 ms on its own worker thread. Intermediate
    // frames may be skipped. Create/destroy the facade on the caller thread.
    CalculationControl(core::FrameRepositoryPtr input, QObject *parent = nullptr,
                       IFEFactory factory = IFEFactory(),
                       storage::WriterFactory writerFactory = storage::WriterFactory(),
                       core::FrameRepositoryPtr imuInput = {});
    ~CalculationControl() override;
    void setConfiguration(const CalculationConfiguration &configuration);
    // Persist addresses by mounting position. A changed order invalidates the IMU reference.
    // Success is acknowledged by imuMountingOrderAccepted.
    void setImuMountingOrder(const ImuMountingOrder &order);
    // Select IMU solving with a complete reference round. A successful FBG
    // setConfiguration() selects FBG again. Both emit configurationAccepted.
    void setImuReference(const core::FrameSnapshotPtr &snapshot);
    // Switch inputs and clear the previous result without reapplying calibration.
    quint64 selectReconstructionMethod(ReconstructionMethod method);
    quint64 setYzxProfile(std::shared_ptr<const YzxFiveIFE> algorithm, const Strain &reference);
    void setRunning(bool enabled);
    void setModel(const core::ModelData &model);
    void setGpuDeformationEnabled(bool enabled);
    void clearModel();
    // Register external displayed points (ID -> original {x,y,z} in mm) so
    // each solved frame also evaluates their deformed coordinates/displacements.
    void setExternalPoints(const core::PointMap &points);
    // Replay/manual input when constructed without a repository. Complete,
    // immutable snapshots only; do not combine replay with automatic polling.
    void submitFrame(const core::FrameSnapshotPtr &snapshot);
    // Isolated replay injection hooks: bypass live storage writers.
    void submitReplayFrame(const core::FrameSnapshotPtr &snapshot);
    void submitReplayStrain(const core::FrameSnapshotPtr &sourceFrame,
                            const QVector<double> &strain);
    void submitReplayDofs(const core::FrameSnapshotPtr &sourceFrame, const QString &algorithmId,
                          const QVector<double> &dofs);
    QString activeAlgorithmId() const;
    core::CalculationRepositoryPtr dataModel() const {
        return m_output;
    }
    storage::InterrogatorStorageControl &interrogatorStorage() const {
        return *m_interrogatorStorage;
    }
    storage::ImuStorageControl &imuStorage() const {
        return *m_imuStorage;
    }
public slots:
    // Import/replace the entire original point map. Re-submit edited points
    // to replace the model. Accepted asynchronously via modelAccepted(revision);
    // rejected input leaves the previous model intact and emits errorOccurred.
    void setRawPointMap(const fosd::core::PointMap &rawPointMap);
signals:
    void resultReady(const fosd::core::CalculationResultPtr &result);
    void calibratedReady(const fosd::core::CalibratedDataPtr &data);
    void errorOccurred(const fosd::Calculation::CalculationError &error);
    void modelAccepted(quint64 revision);
    void configurationAccepted(quint64 revision);
    // Emitted with the active mapping after startup or a successful save.
    void imuMountingOrderAvailable(const fosd::Calculation::ImuMountingOrder &order);
    void imuMountingOrderAccepted(quint64 revision, bool changed);
    void requestConfigure(const fosd::Calculation::CalculationConfiguration &configuration);
    void requestSetImuMountingOrder(const fosd::Calculation::ImuMountingOrder &order);
    void requestSetImuReference(const fosd::core::FrameSnapshotPtr &snapshot);
    void requestSetModel(const fosd::core::ModelData &model);
    void requestClearModel();
    void requestSetExternalPoints(const fosd::core::PointMap &points);
    void requestRunning(bool enabled);
    void runningChanged(bool enabled);
    void requestFrame(const fosd::core::FrameSnapshotPtr &snapshot);
    void requestReplayFrame(const fosd::core::FrameSnapshotPtr &snapshot);
    void requestReplayStrain(const fosd::core::FrameSnapshotPtr &sourceFrame,
                             const QVector<double> &strain);
    void requestReplayDofs(const fosd::core::FrameSnapshotPtr &sourceFrame,
                           const QString &algorithmId, const QVector<double> &dofs);

private:
    std::shared_ptr<core::CalculationRepository> m_output;
    QThread m_thread;
    detail::CalculationWorker *m_worker = nullptr;
    std::unique_ptr<storage::InterrogatorStorageControl> m_interrogatorStorage;
    std::unique_ptr<storage::ImuStorageControl> m_imuStorage;
};

} // namespace Calculation
} // namespace fosd
Q_DECLARE_METATYPE(fosd::Calculation::CalculationConfiguration)
Q_DECLARE_METATYPE(fosd::Calculation::ImuMountingOrder)
Q_DECLARE_METATYPE(fosd::Calculation::CalculationError)
