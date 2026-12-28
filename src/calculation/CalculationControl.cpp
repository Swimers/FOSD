#include "CalculationControl.h"
#include "config/ParameterStore.h"
#include "fbg/HYYIFE.h"
#include "fbg/Wing3FbgIFE.h"
#include "imu/ImuBSplineSurface.h"
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace fosd {
namespace Calculation {
namespace {
std::unique_ptr<IFrameIFE> createHYY() {
    return std::unique_ptr<IFrameIFE>(new HYYIFE);
}

bool validateModel(const core::ModelData &model, QString *error) {
    if (model.isEmpty()) {
        *error = QStringLiteral("Model must contain at least one point");
        return false;
    }
    for (auto point = model.constBegin(); point != model.constEnd(); ++point) {
        const auto &xyz = point.value();
        if (point.key() < 0 || xyz.size() != 3 || !std::isfinite(xyz[0]) ||
            !std::isfinite(xyz[1]) || !std::isfinite(xyz[2])) {
            *error = QStringLiteral(
                         "Model point %1 requires a nonnegative ID and three finite coordinates")
                         .arg(qlonglong(point.key()));
            return false;
        }
    }
    return true;
}
} // namespace
namespace detail {
CalculationWorker::CalculationWorker(core::FrameRepositoryPtr input,
                                     std::shared_ptr<core::CalculationRepository> output,
                                     IFEFactory factory, core::FrameRepositoryPtr imuInput)
    : m_input(std::move(input)), m_imuInput(std::move(imuInput)), m_output(std::move(output)),
      m_factory(std::move(factory)) {
}

void CalculationWorker::initialize() {
    m_calibration = new StrainCalibration(this);
    CalculationConfiguration saved;
    QString error;
    config::ParameterStore store;
    if (!store.initialize(&saved, &error))
        reportError(QStringLiteral("configuration"), error);
    m_imuMountingOrderReady = store.initialize(&m_imuMountingOrder, &error);
    if (m_imuMountingOrderReady)
        emit imuMountingOrderAvailable(m_imuMountingOrder);
    else
        reportError(QStringLiteral("imuMountingOrder"), error);
    // Do not start solving automatically: the application owns acquisition and
    // baseline activation. Saved typed parameters remain available via ParameterStore.

    if (m_input || m_imuInput) {
        // Read the latest immutable snapshot directly, without a UI signal relay.
        QTimer *timer = new QTimer(this);
        timer->setInterval(10);
        connect(timer, &QTimer::timeout, this, &CalculationWorker::pollLatest);
        timer->start();
    }
}

void CalculationWorker::setRunning(bool enabled) { m_running = enabled; m_seenFrame.reset(); }

void CalculationWorker::setGpuDeformation(bool enabled) { m_gpuDeformationEnabled = enabled; }

void CalculationWorker::refreshCompiledWeights() {
    m_compiledWeights.reset();
    if (!m_model)
        return;
    if (m_method == ReconstructionMethod::ImuBSplineSurface) {
        m_compiledWeights = ImuBSplineSurface::compileModelWeights(
            *m_model, m_modelRevision, m_configurationRevision);
        return;
    }
    const IFrameIFE *algorithm = isImuMembraneMethod(m_method)
        ? static_cast<const IFrameIFE *>(m_imuMembraneAlgorithm.get())
        : (m_method == ReconstructionMethod::ImuBSpline
               ? static_cast<const IFrameIFE *>(m_imuDisplacementAlgorithm.get())
               : fbgAlgorithm());
    if (algorithm && algorithm->supportsLinearWeightCompilation())
        m_compiledWeights = algorithm->compileModelWeights(
            *m_model, m_modelRevision, m_configurationRevision);
}

quint64 CalculationWorker::selectReconstructionMethod(ReconstructionMethod method) {
    m_method = method;
    m_compiledWeights.reset();
    m_methodCode.store(int(method), std::memory_order_relaxed);
    m_output->clear();
    m_seenFrame.reset();
    ++m_configurationRevision;
    refreshCompiledWeights();
    return m_configurationRevision;
}

quint64 CalculationWorker::setYzxProfile(std::shared_ptr<const YzxFiveIFE> algorithm,
                                         const Strain &reference) {
    m_yzx = std::move(algorithm);
    m_yzxReference = reference;
    m_yzxCalibrationConfigured = false;
    m_compiledWeights.reset();
    m_seenFrame.reset();
    m_output->clear();
    ++m_configurationRevision;
    refreshCompiledWeights();
    return m_configurationRevision;
}

const IFrameIFE *CalculationWorker::fbgAlgorithm() const {
    if (m_method == ReconstructionMethod::YzxFiveIfe) return m_yzx.get();
    return m_method == ReconstructionMethod::Wing3FbgIfe ? m_wing3Algorithm.get() : m_algorithm.get();
}

void CalculationWorker::shutdown() {
    m_stopping = true;
    const auto timers = findChildren<QTimer *>();
    for (QTimer *timer : timers)
        timer->stop();
}

void CalculationWorker::configure(const CalculationConfiguration &configuration) {
    StrainCalibration validation;
    validation.setCalibrationStrainData(configuration.strainCalibration);
    validation.setCalibrationChannelData(configuration.channelCalibration);
    if (!validation.checkPara()) {
        reportError(QStringLiteral("configuration"), validation.lastError());
        return;
    }
    auto algorithm = m_factory();
    if (!algorithm) {
        reportError(QStringLiteral("configuration"),
                    QStringLiteral("IFE factory returned no algorithm"));
        return;
    }
    QString persistError;
    if (!config::ParameterStore().write(configuration, true, &persistError)) { reportError("configuration", persistError); return; }
    if (isImuMethod(m_method)) {
        m_method = ReconstructionMethod::HyyIfe;
        m_methodCode.store(int(m_method), std::memory_order_relaxed);
        m_output->clear();
    }
    m_algorithm = std::move(algorithm);
    m_compiledWeights.reset();
    m_wing3Algorithm.reset(new Wing3FbgIFE);
    m_yzxCalibrationConfigured = m_method == ReconstructionMethod::YzxFiveIfe;
    m_calibration->setCalibrationStrainData(configuration.strainCalibration);
    m_calibration->setCalibrationChannelData(configuration.channelCalibration);
    m_seenFrame.reset();
    ++m_configurationRevision;
    refreshCompiledWeights();
    emit configurationAccepted(m_configurationRevision);
}

void CalculationWorker::setImuMountingOrder(const ImuMountingOrder &order) {
    QString error;
    if (!config::ParameterStore().write(order, true, &error)) {
        reportError(QStringLiteral("imuMountingOrder"), error);
        return;
    }
    const bool bsplineChanged = !m_imuMountingOrderReady ||
                                order.sensorAddresses != m_imuMountingOrder.sensorAddresses;
    const bool membraneChanged = !m_imuMountingOrderReady ||
                                 order.membraneSensorAddresses != m_imuMountingOrder.membraneSensorAddresses;
    const bool changed = bsplineChanged || membraneChanged;
    if (changed) {
        m_imuMountingOrder = order;
        m_imuMountingOrderReady = true;
        if (bsplineChanged)
            m_imuDisplacementAlgorithm.reset();
        if (membraneChanged)
            m_imuMembraneAlgorithm.reset();
        if ((m_method == ReconstructionMethod::ImuBSpline && bsplineChanged) ||
            (m_method == ReconstructionMethod::ImuBSplineSurface && bsplineChanged) ||
            (isImuMembraneMethod(m_method) && membraneChanged))
            selectReconstructionMethod(m_method);
    }
    emit imuMountingOrderAvailable(m_imuMountingOrder);
    emit imuMountingOrderAccepted(m_configurationRevision, changed);
}

void CalculationWorker::setImuReference(const core::FrameSnapshotPtr &snapshot) {
    if (!m_imuMountingOrderReady) {
        reportError(QStringLiteral("configuration"), QStringLiteral("Set a valid IMU mounting order first"),
                    snapshot ? snapshot->revision : 0);
        return;
    }
    const auto frame = snapshot ? std::dynamic_pointer_cast<const core::ImuFrame>(snapshot->data)
                                : nullptr;
    if (isImuMembraneMethod(m_method)) {
        ImuMembraneIFE::Settings settings;
        settings.surfaceType = m_method == ReconstructionMethod::ImuQ81m
                                   ? ImuMembraneIFE::SurfaceType::Q8
                                   : ImuMembraneIFE::SurfaceType::Lagrange;
        settings.sensorAddresses = m_imuMountingOrder.membraneSensorAddresses;
        std::unique_ptr<ImuMembraneIFE> algorithm(new ImuMembraneIFE(settings));
        if (!frame || !algorithm->setReferenceFrame(*frame)) {
            reportError(QStringLiteral("configuration"), QStringLiteral("Invalid IMU reference surface"),
                        snapshot ? snapshot->revision : 0);
            return;
        }
        m_imuMembraneAlgorithm = std::move(algorithm);
        m_compiledWeights.reset();
        emit configurationAccepted(selectReconstructionMethod(m_method));
        return;
    }
    ImuBSplineIFE::Settings settings;
    settings.mountingOrder = m_imuMountingOrder;
    std::unique_ptr<ImuBSplineIFE> algorithm(new ImuBSplineIFE(settings));
    if (!frame || !algorithm->setReferenceFrame(*frame)) {
        reportError(QStringLiteral("configuration"), QStringLiteral("Invalid IMU reference surface"),
                    snapshot ? snapshot->revision : 0);
        return;
    }
    m_imuDisplacementAlgorithm = std::move(algorithm);
    m_compiledWeights.reset();
    emit configurationAccepted(selectReconstructionMethod(ReconstructionMethod::ImuBSpline));
}

void CalculationWorker::setModel(const core::ModelData &model) {
    QString error;
    if (!validateModel(model, &error)) {
        reportError(QStringLiteral("model"), error);
        return;
    }
    m_model = std::make_shared<const core::ModelData>(model);
    m_seenFrame.reset();
    ++m_modelRevision;
    refreshCompiledWeights();
    emit modelAccepted(m_modelRevision);
}

void CalculationWorker::pollLatest() {
    if (m_stopping || !m_running || m_method == ReconstructionMethod::ModelPreview)
        return;
    const bool imu = isImuMethod(m_method);
    const auto &input = imu ? m_imuInput : m_input;
    const bool ready = imu ? m_imuMountingOrderReady &&
                             (m_method == ReconstructionMethod::ImuBSplineSurface ||
                              (isImuMembraneMethod(m_method) ? bool(m_imuMembraneAlgorithm)
                                                             : bool(m_imuDisplacementAlgorithm)))
                           : bool(fbgAlgorithm());
    if (!input || !ready)
        return;
    const auto snapshot = input->latest();
    if (snapshot && snapshot != m_seenFrame)
        processFrame(snapshot);
}

void CalculationWorker::clearModel() {
    m_model.reset();
    m_compiledWeights.reset();
    m_output->clear();
    m_seenFrame.reset();
}

void CalculationWorker::setExternalPoints(const core::PointMap &points) {
    for (auto point = points.constBegin(); point != points.constEnd(); ++point) {
        const auto &xyz = point.value();
        if (point.key() < 0 || xyz.size() != 3 || !std::isfinite(xyz[0]) ||
            !std::isfinite(xyz[1]) || !std::isfinite(xyz[2])) {
            reportError(QStringLiteral("externalPoints"),
                        QStringLiteral(
                            "External point %1 requires a nonnegative ID and three finite coordinates")
                            .arg(qlonglong(point.key())));
            return;
        }
    }
    if (points == m_externalPoints)
        return;
    m_externalPoints = points;
    m_seenFrame.reset();
}

void CalculationWorker::processFrame(const core::FrameSnapshotPtr &snapshot) {
    processFrameInternal(snapshot, false);
}

void CalculationWorker::processReplayFrame(const core::FrameSnapshotPtr &snapshot) {
    processFrameInternal(snapshot, true);
}

const IFrameIFE *CalculationWorker::resolveReplayAlgorithm(const QString &algorithmId,
                                                           bool allowCreate) {
    const QString targetId =
        algorithmId.isEmpty() ? algorithmIdForMethod(m_method) : algorithmId;
    if (targetId == QStringLiteral("YZX.Five.IFE"))
        return m_yzx.get();
    if (targetId == QStringLiteral("HYY.IFE")) {
        if (m_algorithm)
            return m_algorithm.get();
        if (allowCreate && m_factory) {
            if (m_replayAlgorithmCacheId != targetId || !m_replayAlgorithmCache) {
                m_replayAlgorithmCache = m_factory();
                m_replayAlgorithmCacheId = m_replayAlgorithmCache ? targetId : QString();
            }
            return m_replayAlgorithmCache.get();
        }
        return nullptr;
    }
    if (targetId == QStringLiteral("FBG.Wing3")) {
        if (m_wing3Algorithm)
            return m_wing3Algorithm.get();
        if (allowCreate) {
            if (m_replayAlgorithmCacheId != targetId || !m_replayAlgorithmCache) {
                m_replayAlgorithmCache.reset(new Wing3FbgIFE);
                m_replayAlgorithmCacheId = targetId;
            }
            return m_replayAlgorithmCache.get();
        }
        return nullptr;
    }
    if (targetId == QStringLiteral("IMU.BSpline")) {
        if (m_imuDisplacementAlgorithm)
            return m_imuDisplacementAlgorithm.get();
        if (allowCreate) {
            if (m_replayAlgorithmCacheId != targetId || !m_replayAlgorithmCache) {
                m_replayAlgorithmCache.reset(new ImuBSplineIFE);
                m_replayAlgorithmCacheId = targetId;
            }
            return m_replayAlgorithmCache.get();
        }
        return nullptr;
    }
    if (targetId == QStringLiteral("IMU.Lagrange1m") ||
        targetId == QStringLiteral("IMU.Q81m")) {
        if (m_imuMembraneAlgorithm && m_imuMembraneAlgorithm->IFEId() == targetId)
            return m_imuMembraneAlgorithm.get();
        if (allowCreate) {
            if (m_replayAlgorithmCacheId != targetId || !m_replayAlgorithmCache) {
                const auto type = targetId == QStringLiteral("IMU.Q81m")
                                      ? ImuMembraneIFE::SurfaceType::Q8
                                      : ImuMembraneIFE::SurfaceType::Lagrange;
                m_replayAlgorithmCache.reset(new ImuMembraneIFE(type));
                m_replayAlgorithmCacheId = targetId;
            }
            return m_replayAlgorithmCache.get();
        }
        return nullptr;
    }
    return nullptr;
}

void CalculationWorker::processReplayStrain(const core::FrameSnapshotPtr &sourceFrame,
                                            const QVector<double> &strain) {
    if (m_stopping || m_method == ReconstructionMethod::ModelPreview)
        return;
    const quint64 revision = sourceFrame ? sourceFrame->revision : 0;
    if (!isFbgMethod(m_method)) {
        reportError(QStringLiteral("replay"),
                    QStringLiteral("Strain replay requires an FBG reconstruction method"),
                    revision);
        return;
    }
    const IFrameIFE *activeAlgorithm =
        resolveReplayAlgorithm(algorithmIdForMethod(m_method), true);
    if (!activeAlgorithm) {
        reportError(QStringLiteral("replay"),
                    QStringLiteral("No active FBG algorithm available for strain replay"),
                    revision);
        return;
    }
    m_seenFrame = sourceFrame;
    Strain eps(strain.cbegin(), strain.cend());
    const auto dofs = activeAlgorithm->calculateDofs(eps);
    if (dofs.empty()) {
        reportError(QStringLiteral("replay"),
                    QStringLiteral("Strain replay failed for %1").arg(activeAlgorithm->IFEId()),
                    revision);
        return;
    }
    core::CalibratedData data;
    data.sourceFrame = sourceFrame;
    data.configurationRevision = m_configurationRevision;
    data.selectedStrains = strain;
    emit calibratedReady(std::make_shared<const core::CalibratedData>(std::move(data)));
    if (m_model)
        publishResult(sourceFrame, *activeAlgorithm, dofs, eps, true);
}

void CalculationWorker::processReplayDofs(const core::FrameSnapshotPtr &sourceFrame,
                                          const QString &algorithmId,
                                          const QVector<double> &dofs) {
    if (m_stopping || m_method == ReconstructionMethod::ModelPreview)
        return;
    const quint64 revision = sourceFrame ? sourceFrame->revision : 0;
    const QString activeId = algorithmIdForMethod(m_method);
    const QString resolvedId = algorithmId.isEmpty() ? activeId : algorithmId;
    if (!algorithmId.isEmpty() && !activeId.isEmpty() && algorithmId != activeId) {
        reportError(QStringLiteral("replay"),
                    QStringLiteral("Recorded algorithm '%1' does not match active method '%2'")
                        .arg(algorithmId, activeId),
                    revision);
        return;
    }
    if (!m_model)
        return;
    m_seenFrame = sourceFrame;
    if (resolvedId == QStringLiteral("IMU.BSpline.Surface")) {
        publishSurfaceHeights(sourceFrame, dofs, true);
        return;
    }
    const IFrameIFE *activeAlgorithm = resolveReplayAlgorithm(resolvedId, true);
    if (!activeAlgorithm) {
        reportError(QStringLiteral("replay"),
                    QStringLiteral("No interpolation algorithm available for '%1'").arg(resolvedId),
                    revision);
        return;
    }
    NodeDofs vec(dofs.cbegin(), dofs.cend());
    publishResult(sourceFrame, *activeAlgorithm, vec, {}, true);
}

void CalculationWorker::processFrameInternal(const core::FrameSnapshotPtr &snapshot,
                                             bool isReplay) {
    if (m_stopping || m_method == ReconstructionMethod::ModelPreview)
        return;
    const quint64 revision = snapshot ? snapshot->revision : 0;
    if (isImuMethod(m_method)) {
        if (!m_imuMountingOrderReady) {
            reportError(QStringLiteral("solve"), QStringLiteral("Set a valid IMU mounting order first"), revision);
            return;
        }
        const bool direct = m_method == ReconstructionMethod::ImuBSplineSurface;
        const bool membrane = isImuMembraneMethod(m_method);
        if (!direct && (membrane ? !m_imuMembraneAlgorithm : !m_imuDisplacementAlgorithm)) {
            if (!isReplay)
                reportError(QStringLiteral("solve"), QStringLiteral("Set an IMU reference first"), revision);
            return;
        }
        m_seenFrame = snapshot;
        const auto imu = snapshot ? std::dynamic_pointer_cast<const core::ImuFrame>(snapshot->data)
                                  : nullptr;
        if (!imu) {
            reportError(QStringLiteral("frame"), QStringLiteral("Expected a complete IMU snapshot"),
                        revision);
            return;
        }
        if (!m_model)
            return;
        if (direct) {
            publishSurfaceResult(snapshot, *imu, isReplay);
            return;
        }
        if (membrane) {
            const auto dofs = m_imuMembraneAlgorithm->calculateFrameDofs(*imu);
            if (dofs.empty()) {
                reportError(QStringLiteral("solve"), QStringLiteral("Could not solve the IMU membrane surface"),
                            revision);
                return;
            }
            publishResult(snapshot, *m_imuMembraneAlgorithm, dofs, {}, isReplay);
            return;
        }
        const auto dofs = m_imuDisplacementAlgorithm->calculateFrameDofs(*imu);
        if (dofs.empty()) {
            reportError(QStringLiteral("solve"), QStringLiteral("Could not solve the IMU surface"),
                        revision);
            return;
        }
        publishResult(snapshot, *m_imuDisplacementAlgorithm, dofs, {}, isReplay);
        return;
    }
    const IFrameIFE *activeAlgorithm = fbgAlgorithm();
    if (!activeAlgorithm) {
        reportError(QStringLiteral("solve"), QStringLiteral("Set a valid configuration first"),
                    revision);
        return;
    }
    m_seenFrame = snapshot;
    const auto wavelength =
        snapshot ? std::dynamic_pointer_cast<const core::WavelengthFrame>(snapshot->data) : nullptr;
    if (!wavelength || wavelength->records.isEmpty() ||
        int(wavelength->recordCount) != wavelength->records.size()) {
        reportError(QStringLiteral("frame"),
                    QStringLiteral("Expected a nonempty, consistent wavelength snapshot"),
                    revision);
        return;
    }
    if (m_method == ReconstructionMethod::YzxFiveIfe) {
        core::CalibratedData data;
        const auto values = YzxFiveIFE::wavelengths(*wavelength, &data.sourceIndices);
        Strain calibratedValues = values;
        Strain calibratedReference = m_yzxReference;
        if (m_yzxCalibrationConfigured) {
            calibratedValues = m_calibration->applyWavelengthCalibration(values);
            calibratedReference = m_calibration->applyWavelengthCalibration(m_yzxReference);
            if (calibratedValues.empty() || calibratedReference.empty()) {
                reportError(QStringLiteral("calibration"), m_calibration->lastError(), revision);
                return;
            }
        }
        const auto eps = YzxFiveIFE::directional(calibratedValues, calibratedReference);
        const auto dofs = activeAlgorithm->calculateDofs(eps);
        if (dofs.empty()) {
            reportError("solve", QStringLiteral("YZX requires CH0/2/4/6/8 S0..5 and valid references"), revision);
            return;
        }
        data.sourceFrame = snapshot;
        data.configurationRevision = m_configurationRevision;
        data.selectedStrains = QVector<double>(eps.cbegin(), eps.cend());
        data.calibratedStrains.fill(std::numeric_limits<double>::quiet_NaN(), wavelength->records.size());
        for (int i = 0; i < data.sourceIndices.size(); ++i)
            data.calibratedStrains[data.sourceIndices[i]] = data.selectedStrains[i];
        const auto calPtr = std::make_shared<const core::CalibratedData>(std::move(data));
        emit calibratedReady(calPtr);
        if (!isReplay)
            emit liveCalibratedReady(calPtr);
        if (m_model) publishResult(snapshot, *activeAlgorithm, dofs, eps, isReplay);
        return;
    }
    Wavelength values;
    values.reserve(size_t(wavelength->records.size()));
    for (const auto &record : wavelength->records)
        values.push_back(double(record.wavelength));
    const Strain calibratedWavelength = m_calibration->applyWavelengthCalibration(values);
    if (calibratedWavelength.empty()) {
        reportError(QStringLiteral("calibration"), m_calibration->lastError(), revision);
        return;
    }
    const Strain calibratedStrain = m_calibration->applyStrainCalibration(calibratedWavelength);
    if (calibratedStrain.empty()) {
        reportError(QStringLiteral("calibration"), m_calibration->lastError(), revision);
        return;
    }
    const Strain strains = m_calibration->rearrangeCalibration(calibratedStrain);
    if (strains.empty()) {
        reportError(QStringLiteral("calibration"), m_calibration->lastError(), revision);
        return;
    }

    core::CalibratedData hardware;
    hardware.sourceFrame = snapshot;
    hardware.configurationRevision = m_configurationRevision;
    hardware.calibratedWavelengths = QVector<double>(calibratedWavelength.cbegin(), calibratedWavelength.cend());
    hardware.calibratedStrains = QVector<double>(calibratedStrain.cbegin(), calibratedStrain.cend());
    hardware.selectedStrains = QVector<double>(strains.cbegin(), strains.cend());
    {
        const auto &indices = m_calibration->getCalibrationChannelData().channelIndices;
        hardware.sourceIndices = QVector<int>(indices.cbegin(), indices.cend());
    }
    const auto hwPtr = std::make_shared<const core::CalibratedData>(std::move(hardware));
    emit calibratedReady(hwPtr);
    if (!isReplay)
        emit liveCalibratedReady(hwPtr);

    // Hardware calibration does not require an imported geometric model.
    if (!m_model)
        return;
    const auto dofs = activeAlgorithm->calculateDofs(strains);
    if (dofs.empty()) {
        reportError(QStringLiteral("solve"),
                    QStringLiteral("Could not solve FBG deformation for %1")
                        .arg(activeAlgorithm->IFEId()),
                    revision);
        return;
    }
    publishResult(snapshot, *activeAlgorithm, dofs, strains, isReplay);
}

void CalculationWorker::publishResult(const core::FrameSnapshotPtr &snapshot,
                                      const IFrameIFE &algorithm, const NodeDofs &dofs,
                                      const Strain &strains, bool isReplay) {
    core::CalculationResult result;
    result.sourceFrame = snapshot;
    result.algorithmId = algorithm.IFEId();
    result.modelRevision = m_modelRevision;
    result.configurationRevision = m_configurationRevision;
    result.strains = QVector<double>(strains.cbegin(), strains.cend());
    result.nodeDofs = QVector<double>(dofs.cbegin(), dofs.cend());
    result.compiledModel = m_compiledWeights;
    const std::vector<double> dofVector(dofs.cbegin(), dofs.cend());
    if (m_compiledWeights) {
        if (!std::all_of(dofVector.begin(), dofVector.end(),
                         [](double value) { return std::isfinite(value); })) {
            reportError(QStringLiteral("interpolation"), QStringLiteral("Nonfinite DOF frame"),
                        snapshot ? snapshot->revision : 0);
            return;
        }
        if (m_gpuDeformationEnabled) {
            result.gpuDeferredPoints = true;
        } else if (!m_compiledWeights->evaluateAllMm(dofVector.data(), dofVector.size(),
                                                     result.flatDisplacementsMm)) {
            reportError(QStringLiteral("interpolation"), QStringLiteral("Nonfinite compiled model result"),
                        snapshot ? snapshot->revision : 0);
            return;
        }
    }

    if (!result.gpuDeferredPoints) {
        uint32_t vertexIndex = 0;
        for (auto point = m_model->constBegin(); point != m_model->constEnd(); ++point, ++vertexIndex) {
            const auto &xyz = point.value();
            QVector<double> delta(3), deformed(3);
            if (!result.flatDisplacementsMm.empty()) {
                const double *flat = result.flatDisplacementsMm.data() + size_t(vertexIndex) * 3;
                for (int axis = 0; axis < 3; ++axis) {
                    delta[axis] = flat[axis];
                    deformed[axis] = xyz[axis] + delta[axis];
                }
            } else {
                const Displacement displacement = algorithm.calculateDisplacement(
                    {xyz[0], xyz[1], xyz[2]}, dofs);
                for (int axis = 0; axis < 3; ++axis) {
                    delta[axis] = displacement[size_t(axis)] * 1000.0;
                    deformed[axis] = xyz[axis] + delta[axis];
                }
            }
            for (int axis = 0; axis < 3; ++axis) {
                if (!std::isfinite(delta[axis]) || !std::isfinite(deformed[axis])) {
                    reportError(QStringLiteral("interpolation"),
                                QStringLiteral("Nonfinite model result at point %1").arg(point.key()),
                                snapshot ? snapshot->revision : 0);
                    return;
                }
            }
            result.displacementMap.insert(point.key(), delta);
            result.deformedModel.insert(point.key(), deformed);
        }
    }

    for (auto point = m_externalPoints.constBegin(); point != m_externalPoints.constEnd(); ++point) {
        const auto &xyz = point.value();
        const Displacement displacement = algorithm.calculateDisplacement(
            {xyz[0], xyz[1], xyz[2]}, dofs);
        QVector<double> delta(3), deformed(3);
        bool finite = true;
        for (int axis = 0; axis < 3; ++axis) {
            delta[axis] = displacement[size_t(axis)] * 1000.0;
            deformed[axis] = xyz[axis] + delta[axis];
            if (!std::isfinite(delta[axis]) || !std::isfinite(deformed[axis])) {
                finite = false;
                break;
            }
        }
        if (finite) {
            result.externalDisplacementMap.insert(point.key(), delta);
            result.externalDeformedModel.insert(point.key(), deformed);
        }
    }
    const auto published = m_output->publish(std::move(result));
    emit resultReady(published);
    if (!isReplay)
        emit liveResultReady(published);
}

void CalculationWorker::publishSurfaceResult(const core::FrameSnapshotPtr &snapshot,
                                             const core::ImuFrame &frame, bool isReplay) {
    ImuBSplineSurface::ControlHeights heights;
    if (!ImuBSplineSurface::fit(frame, heights, m_imuMountingOrder)) {
        reportError(QStringLiteral("solve"), QStringLiteral("Could not solve the IMU surface"),
                    snapshot->revision);
        return;
    }
    QVector<double> nodeDofs(int(heights.size()));
    std::copy(heights.begin(), heights.end(), nodeDofs.begin());
    publishSurfaceHeights(snapshot, nodeDofs, isReplay);
}

void CalculationWorker::publishSurfaceHeights(const core::FrameSnapshotPtr &snapshot,
                                              const QVector<double> &heightsVec, bool isReplay) {
    ImuBSplineSurface::ControlHeights heights;
    if (size_t(heightsVec.size()) != heights.size()) {
        reportError(QStringLiteral("replay"),
                    QStringLiteral("Expected %1 surface control heights, got %2")
                        .arg(int(heights.size())).arg(heightsVec.size()),
                    snapshot ? snapshot->revision : 0);
        return;
    }
    if (!std::all_of(heightsVec.cbegin(), heightsVec.cend(),
                     [](double value) { return std::isfinite(value); })) {
        reportError(QStringLiteral("interpolation"), QStringLiteral("Nonfinite surface DOF frame"),
                    snapshot ? snapshot->revision : 0);
        return;
    }
    std::copy(heightsVec.cbegin(), heightsVec.cend(), heights.begin());
    core::CalculationResult result;
    result.sourceFrame = snapshot;
    result.algorithmId = QStringLiteral("IMU.BSpline.Surface");
    result.modelRevision = m_modelRevision;
    result.configurationRevision = m_configurationRevision;
    result.geometrySource = core::GeometrySource::SurfacePositions;
    result.nodeDofs = heightsVec;
    result.compiledModel = m_compiledWeights;
    const std::vector<double> dofVector(heightsVec.cbegin(), heightsVec.cend());
    if (m_compiledWeights) {
        if (m_gpuDeformationEnabled) {
            result.gpuDeferredPoints = true;
        } else if (!m_compiledWeights->evaluateAllMm(dofVector.data(), dofVector.size(),
                                                     result.flatDisplacementsMm)) {
            reportError(QStringLiteral("interpolation"), QStringLiteral("Nonfinite surface result"),
                        snapshot ? snapshot->revision : 0);
            return;
        }
    }
    if (!result.gpuDeferredPoints) {
        uint32_t vertexIndex = 0;
        for (auto point = m_model->constBegin(); point != m_model->constEnd(); ++point, ++vertexIndex) {
            const auto &xyz = point.value();
            double x = xyz[0], y = xyz[1], z = 0.0;
            if (!result.flatDisplacementsMm.empty()) {
                const double *flat = result.flatDisplacementsMm.data() + size_t(vertexIndex) * 3;
                x = flat[0]; y = flat[1]; z = flat[2];
            } else {
                z = ImuBSplineSurface::heightMm(x, y, heights);
            }
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
                reportError(QStringLiteral("interpolation"),
                            QStringLiteral("Invalid surface height at point %1").arg(point.key()),
                            snapshot ? snapshot->revision : 0);
                return;
            }
            result.deformedModel.insert(point.key(), {x, y, z});
        }
    }
    for (auto point = m_externalPoints.constBegin(); point != m_externalPoints.constEnd(); ++point) {
        const auto &xyz = point.value();
        const double z = ImuBSplineSurface::heightMm(xyz[0], xyz[1], heights);
        if (std::isfinite(z))
            result.externalDeformedModel.insert(point.key(), {xyz[0], xyz[1], z});
    }
    const auto published = m_output->publish(std::move(result));
    emit resultReady(published);
    if (!isReplay)
        emit liveResultReady(published);
}

void CalculationWorker::reportError(const QString &operation, const QString &message,
                                    quint64 revision) {
    CalculationError error;
    error.operation = operation;
    error.message = message;
    error.sourceRevision = revision;
    emit errorOccurred(error);
}
} // namespace detail

CalculationControl::CalculationControl(QObject *parent)
    : CalculationControl(core::FrameRepositoryPtr(), parent) {
}

CalculationControl::CalculationControl(core::FrameRepositoryPtr input, QObject *parent,
                                       IFEFactory factory, storage::WriterFactory writerFactory,
                                       core::FrameRepositoryPtr imuInput)
    : QObject(parent), m_output(std::make_shared<core::CalculationRepository>()),
      m_worker(new detail::CalculationWorker(
          std::move(input), m_output, factory ? std::move(factory) : IFEFactory(createHYY),
          std::move(imuInput))) {
    qRegisterMetaType<CalculationConfiguration>("fosd::Calculation::CalculationConfiguration");
    qRegisterMetaType<ImuMountingOrder>("fosd::Calculation::ImuMountingOrder");
    qRegisterMetaType<CalculationError>("fosd::Calculation::CalculationError");
    qRegisterMetaType<core::PointMap>("fosd::core::PointMap");
    qRegisterMetaType<core::ModelData>("fosd::core::ModelData");
    qRegisterMetaType<core::FrameSnapshotPtr>("fosd::core::FrameSnapshotPtr");
    qRegisterMetaType<core::CalculationResultPtr>("fosd::core::CalculationResultPtr");

    m_interrogatorStorage.reset(
        new storage::InterrogatorStorageControl(m_thread, writerFactory));
    m_imuStorage.reset(new storage::ImuStorageControl(m_thread, std::move(writerFactory)));
    m_worker->moveToThread(&m_thread);

    connect(&m_thread, &QThread::started, m_worker, &detail::CalculationWorker::initialize);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(this, &CalculationControl::requestConfigure, m_worker,
            &detail::CalculationWorker::configure, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestSetImuMountingOrder, m_worker,
            &detail::CalculationWorker::setImuMountingOrder, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestSetImuReference, m_worker,
            &detail::CalculationWorker::setImuReference, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestSetModel, m_worker,
            &detail::CalculationWorker::setModel, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestClearModel, m_worker,
            &detail::CalculationWorker::clearModel, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestSetExternalPoints, m_worker,
            &detail::CalculationWorker::setExternalPoints, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestFrame, m_worker,
            &detail::CalculationWorker::processFrame, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestReplayFrame, m_worker,
            &detail::CalculationWorker::processReplayFrame, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestReplayStrain, m_worker,
            &detail::CalculationWorker::processReplayStrain, Qt::QueuedConnection);
    connect(this, &CalculationControl::requestReplayDofs, m_worker,
            &detail::CalculationWorker::processReplayDofs, Qt::QueuedConnection);

    connect(m_worker, &detail::CalculationWorker::resultReady, this,
            &CalculationControl::resultReady);
    connect(m_worker, &detail::CalculationWorker::calibratedReady, this,
            &CalculationControl::calibratedReady);

    // Both receivers live on this same thread; no UI-thread relay or extra queue.
    // Replay frames emit only resultReady/calibratedReady, never live*Ready.
    connect(m_worker, &detail::CalculationWorker::liveCalibratedReady,
            m_interrogatorStorage->m_worker.data(),
            &storage::detail::InterrogatorStorageWorker::writeCalibratedData, Qt::DirectConnection);
    connect(m_worker, &detail::CalculationWorker::liveResultReady,
            m_interrogatorStorage->m_worker.data(),
            &storage::detail::InterrogatorStorageWorker::writeResult, Qt::DirectConnection);

    connect(m_worker, &detail::CalculationWorker::errorOccurred, this,
            &CalculationControl::errorOccurred);
    connect(m_worker, &detail::CalculationWorker::modelAccepted, this,
            &CalculationControl::modelAccepted);
    connect(m_worker, &detail::CalculationWorker::configurationAccepted, this,
            &CalculationControl::configurationAccepted);
    connect(m_worker, &detail::CalculationWorker::imuMountingOrderAvailable, this,
            &CalculationControl::imuMountingOrderAvailable);
    connect(m_worker, &detail::CalculationWorker::imuMountingOrderAccepted, this,
            &CalculationControl::imuMountingOrderAccepted);

    connect(this, &CalculationControl::requestRunning, m_worker, &detail::CalculationWorker::setRunning, Qt::QueuedConnection);
    m_thread.start();
}

CalculationControl::~CalculationControl() {
    // Drain previously submitted calculations before closing their writer.
    QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
    m_interrogatorStorage->shutdown();
    m_imuStorage->shutdown();
    m_thread.quit();
    m_thread.wait();
    m_imuStorage.reset();
    m_interrogatorStorage.reset();
}

void CalculationControl::setRunning(bool enabled) {
    QMetaObject::invokeMethod(m_worker, "setRunning", Qt::BlockingQueuedConnection, Q_ARG(bool, enabled));
    emit runningChanged(enabled);
}

void CalculationControl::setConfiguration(const CalculationConfiguration &configuration) {
    emit requestConfigure(configuration);
}

void CalculationControl::setImuMountingOrder(const ImuMountingOrder &order) {
    emit requestSetImuMountingOrder(order);
}

void CalculationControl::setImuReference(const core::FrameSnapshotPtr &snapshot) {
    emit requestSetImuReference(snapshot);
}

quint64 CalculationControl::selectReconstructionMethod(ReconstructionMethod method) {
    quint64 revision = 0;
    QMetaObject::invokeMethod(m_worker, [this, method, &revision] {
        revision = m_worker->selectReconstructionMethod(method);
    }, Qt::BlockingQueuedConnection);
    return revision;
}

quint64 CalculationControl::setYzxProfile(std::shared_ptr<const YzxFiveIFE> algorithm,
                                          const Strain &reference) {
    quint64 revision = 0;
    QMetaObject::invokeMethod(m_worker, [&] {
        revision = m_worker->setYzxProfile(algorithm, reference);
    }, Qt::BlockingQueuedConnection);
    return revision;
}

void CalculationControl::setGpuDeformationEnabled(bool enabled) {
    QMetaObject::invokeMethod(m_worker, "setGpuDeformation", Qt::BlockingQueuedConnection,
                              Q_ARG(bool, enabled));
}

void CalculationControl::setModel(const core::ModelData &model) {
    emit requestSetModel(model);
}

void CalculationControl::setRawPointMap(const core::PointMap &rawPointMap) {
    setModel(rawPointMap);
}

void CalculationControl::clearModel() {
    emit requestClearModel();
}

void CalculationControl::setExternalPoints(const core::PointMap &points) {
    emit requestSetExternalPoints(points);
}

void CalculationControl::submitFrame(const core::FrameSnapshotPtr &snapshot) {
    if (snapshot && std::dynamic_pointer_cast<const core::ImuFrame>(snapshot->data))
        m_imuStorage->writeImuFrame(snapshot);
    else
        m_interrogatorStorage->writeWavelengthFrame(snapshot);
    emit requestFrame(snapshot);
}

void CalculationControl::submitReplayFrame(const core::FrameSnapshotPtr &snapshot) {
    emit requestReplayFrame(snapshot);
}

void CalculationControl::submitReplayStrain(const core::FrameSnapshotPtr &sourceFrame,
                                            const QVector<double> &strain) {
    emit requestReplayStrain(sourceFrame, strain);
}

void CalculationControl::submitReplayDofs(const core::FrameSnapshotPtr &sourceFrame,
                                          const QString &algorithmId,
                                          const QVector<double> &dofs) {
    emit requestReplayDofs(sourceFrame, algorithmId, dofs);
}

QString CalculationControl::activeAlgorithmId() const {
    return algorithmIdForMethod(ReconstructionMethod(m_worker->methodCode()));
}
} // namespace Calculation
} // namespace fosd
