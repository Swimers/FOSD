#include "FOSD-Classic-QWidgets/model/WorkbenchModel.h"
#include "calculation/imu/ImuMembraneIFE.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include "logging/interfaces/LogCategories.h"
#include <algorithm>
#include <cmath>
namespace fosd {
namespace application {
using namespace communication;
using Calculation::ReconstructionMethod;

namespace {
QString wavelengthLayout(const core::FrameSnapshotPtr &frame) {
    const auto wavelength = frame ? std::dynamic_pointer_cast<const core::WavelengthFrame>(frame->data)
                                  : nullptr;
    QString layout;
    if (wavelength)
        for (const auto &record : wavelength->records)
            layout += QString("/%1:%2").arg(record.channel).arg(record.sensor);
    return layout;
}
} // namespace

WorkbenchModel::WorkbenchModel(QObject *parent)
    : QObject(parent), m_protocol(new protocol::ProtocolControl),
      m_calculation(new Calculation::CalculationControl(m_protocol->dataModel(), nullptr, {}, {},
                                                        m_protocol->imuDataModel())),
      m_replay(new replay::ReplayControl(m_calculation.get())),
      m_visualization(new visualization::VisualizationControl) {
    connect(m_replay.get(), &replay::ReplayControl::imuSampleReplayed, this,
            &WorkbenchModel::replayImuSample);
    connect(m_replay.get(), &replay::ReplayControl::statusChanged, this, [this] {
        emit stateChanged();
        emit dataChanged();
    });
    connect(m_replay.get(), &replay::ReplayControl::errorOccurred, this,
            [this](const replay::ReplayError &e) {
                notice(tr("回放失败（%1）：%2").arg(e.operation, e.message));
            });
    auto &c = m_protocol->communication();
    connect(&c, &communication::ConnectControl::stateChanged, this,
            &WorkbenchModel::transportState);
    connect(&c, &communication::ConnectControl::rawDataReceived, this,
            &WorkbenchModel::rawDataReceived);
    connect(&c, &communication::ConnectControl::requestSend, this, &WorkbenchModel::sendRequested);
    connect(&c, &communication::ConnectControl::requestOpenSerial, this,
            &WorkbenchModel::serialConfigurationChanged);
    connect(&c, &communication::ConnectControl::requestOpenUdp, this,
            &WorkbenchModel::udpConfigurationChanged);
    connect(&c, &communication::ConnectControl::requestOpenTcp, this,
            &WorkbenchModel::tcpConfigurationChanged);
    connect(&c, &communication::ConnectControl::errorOccurred, this,
            [this](const communication::CommunicationError &e) {
                notice(tr("通信失败（%1）：%2").arg(e.operation, e.message));
            });
    connect(&c, &communication::ConnectControl::decoderErrorOccurred, this,
            [this](const communication::DecoderError &e) {
                emit decoderRejected(e);
                notice(tr("拆包 %1：%2").arg(e.operation, e.message));
            });
    connect(m_protocol.get(), &protocol::ProtocolControl::errorOccurred, this,
            [this](const protocol::ProtocolError &e) {
                emit protocolRejected(e);
                notice(tr("协议 %1：%2").arg(e.protocolId, e.message));
            });
    connect(m_protocol.get(), &protocol::ProtocolControl::frameParsed, this,
            &WorkbenchModel::frameReceived);
    connect(m_protocol.get(), &protocol::ProtocolControl::frameIgnored, this,
            &WorkbenchModel::frameIgnored);
    connect(m_protocol.get(), &protocol::ProtocolControl::imuFrameReady, this,
            &WorkbenchModel::imuFrameReceived);
    connect(m_protocol.get(), &protocol::ProtocolControl::imuSampleReady, this,
            &WorkbenchModel::imuMarkerSampleReceived);
    m_imuMarkerTimer.setSingleShot(true);
    m_imuMarkerTimer.setInterval(40);
    connect(&m_imuMarkerTimer, &QTimer::timeout, this,
            &WorkbenchModel::refreshImuMarkerOrientations);
    connect(m_protocol.get(), &protocol::ProtocolControl::imuStateChanged, this,
            &WorkbenchModel::imuTransportState);
    connect(m_protocol.get(), &protocol::ProtocolControl::imuErrorOccurred, this,
            [this](const protocol::ProtocolError &) {
                if (m_imuFrame) {
                    m_imuFrame.reset();
                    emit stateChanged();
                }
            });
    connect(m_protocol.get(), &protocol::ProtocolControl::frameParsed,
            &m_calculation->interrogatorStorage(),
            &storage::InterrogatorStorageControl::writeWavelengthFrame);
    connect(m_protocol.get(), &protocol::ProtocolControl::imuSampleReady,
            &m_calculation->imuStorage(), &storage::ImuStorageControl::writeSample);
    connect(m_calculation.get(), &Calculation::CalculationControl::calibratedReady, this,
            &WorkbenchModel::hardwareReady);
    connect(m_calculation.get(), &Calculation::CalculationControl::resultReady, this,
            &WorkbenchModel::resultReady);
    connect(m_calculation.get(), &Calculation::CalculationControl::modelAccepted, this,
            &WorkbenchModel::modelAccepted);
    connect(m_calculation.get(), &Calculation::CalculationControl::configurationAccepted, this,
            &WorkbenchModel::configurationAccepted);
    connect(m_calculation.get(), &Calculation::CalculationControl::imuMountingOrderAccepted, this,
            &WorkbenchModel::imuMountingOrderAccepted);
    connect(m_calculation.get(), &Calculation::CalculationControl::errorOccurred, this,
            &WorkbenchModel::calculationError);
    auto &interrogatorStorage = m_calculation->interrogatorStorage();
    connect(&interrogatorStorage, &storage::InterrogatorStorageControl::errorOccurred, this,
            &WorkbenchModel::storageError);
    connect(&interrogatorStorage, &storage::InterrogatorStorageControl::started, this,
            &WorkbenchModel::storageStarted);
    connect(&interrogatorStorage, &storage::InterrogatorStorageControl::stopped, this,
            &WorkbenchModel::storageStopped);
    connect(&interrogatorStorage, &storage::InterrogatorStorageControl::progressChanged, this,
            [this](quint64 rows, qint64 bytes) {
                m_recordingRows = rows;
                m_recordingBytes = bytes;
            });
    auto &imuStorage = m_calculation->imuStorage();
    connect(&imuStorage, &storage::ImuStorageControl::errorOccurred, this,
            &WorkbenchModel::imuStorageError);
    connect(&imuStorage, &storage::ImuStorageControl::started, this,
            &WorkbenchModel::imuStorageStarted);
    connect(&imuStorage, &storage::ImuStorageControl::stopped, this,
            &WorkbenchModel::imuStorageStopped);
    connect(&imuStorage, &storage::ImuStorageControl::progressChanged, this,
            [this](quint64 rows, qint64 bytes) {
                m_imuRecordingRows = rows;
                m_imuRecordingBytes = bytes;
            });
    connect(m_visualization.get(), &visualization::VisualizationControl::geometryLoaded, this,
            &WorkbenchModel::modelLoaded);
    connect(m_visualization.get(), &visualization::VisualizationControl::gpuDeformationActiveChanged,
            m_calculation.get(), &Calculation::CalculationControl::setGpuDeformationEnabled);
    connect(m_visualization.get(), &visualization::VisualizationControl::selectionUpdated, this,
            [this](const visualization::PickedPointInfo &) { emit dataChanged(); });
    connect(m_visualization.get(), &visualization::VisualizationControl::pointPicked, this,
            [this](const visualization::PickedPointInfo &) { emit dataChanged(); });
    connect(m_visualization.get(), &visualization::VisualizationControl::keyPointsChanged, this,
            &WorkbenchModel::dataChanged);
    connect(m_visualization.get(), &visualization::VisualizationControl::displayedPointsChanged,
            this, [this] {
                syncCalculationExternalPoints();
                emit dataChanged();
            });
    connect(m_visualization.get(), &visualization::VisualizationControl::displayedPointsUpdated,
            this, &WorkbenchModel::dataChanged);
    connect(m_visualization.get(), &visualization::VisualizationControl::keyPointShapeChanged,
            this, &WorkbenchModel::keyPointShapeChanged);
    connect(m_visualization.get(), &visualization::VisualizationControl::keyPointAxesSettingsChanged,
            this, &WorkbenchModel::keyPointAxesSettingsChanged);
    connect(m_visualization.get(), &visualization::VisualizationControl::displayedPointOrientationsUpdated,
            this, &WorkbenchModel::displayedPointOrientationsChanged);
    connect(m_visualization.get(), &visualization::VisualizationControl::scalarColorSettingsChanged,
            this, [this](const visualization::ScalarColorSettings &) { emit dataChanged(); });
    connect(m_visualization.get(), &visualization::VisualizationControl::errorOccurred, this,
            [this](const QString &message) { notice(tr("可视化失败：%1").arg(message)); });
    m_baselineTimer.setInterval(100);
    connect(&m_baselineTimer, &QTimer::timeout, this, [this] {
        if (m_baselineClock.isValid() && m_baselineClock.elapsed() > m_baselineTimeout) {
            m_baselineClock.invalidate();
            notice(tr("置零失败：采样超时"));
        }
    });
    m_baselineTimer.start();
    m_configuration.strainCalibration.A = 1.0;
    m_storagePreferences.directory = defaultDesktopDirectory();
    m_imuStoragePreferences.directory = defaultDesktopDirectory();
    {
        config::IniConfigStore store(config::ParameterStore::runtimePath());
        QVariant sourceValue;
        const bool useSerial =
            store.readValue("classic.connection", "dataSource", &sourceValue) &&
            sourceValue.toString().trimmed().compare(QStringLiteral("serial"), Qt::CaseInsensitive) == 0;
        m_protocol->setWavelengthSource(useSerial ? protocol::WavelengthSource::Serial
                                                  : protocol::WavelengthSource::Network);

        QVariant fmtVal, precVal, fieldsVal, autoVal, dirVal, customVal;
        if (store.readValue("classic.storage.interrogator", "format", &fmtVal)) {
            m_storagePreferences.format =
                fmtVal.toString().trimmed().compare(QStringLiteral("sqlite"), Qt::CaseInsensitive) == 0
                    ? storage::StorageFormat::SQLite
                    : storage::StorageFormat::Csv;
        }
        if (store.readValue("classic.storage.interrogator", "precision", &precVal)) {
            m_storagePreferences.precision =
                precVal.toString().trimmed().compare(QStringLiteral("full"), Qt::CaseInsensitive) == 0
                    ? storage::PrecisionMode::Full
                    : storage::PrecisionMode::Compact;
        }
        if (store.readValue("classic.storage.interrogator", "fields", &fieldsVal)) {
            bool ok = false;
            const int mask = fieldsVal.toInt(&ok);
            if (ok)
                m_storagePreferences.fields =
                    storage::InterrogatorFields(mask & storage::SupportedInterrogatorFieldMask);
        }
        if (store.readValue("classic.storage.interrogator", "autoName", &autoVal))
            m_storagePreferences.autoName = autoVal.toBool();
        if (store.readValue("classic.storage.interrogator", "directory", &dirVal) &&
            !dirVal.toString().trimmed().isEmpty()) {
            m_storagePreferences.directory = dirVal.toString().trimmed();
        }
        if (store.readValue("classic.storage.interrogator", "customFilePath", &customVal))
            m_storagePreferences.customFilePath = customVal.toString().trimmed();

        QVariant imuFmt, imuPrec, imuFields, imuAuto, imuDir, imuCustom;
        if (store.readValue("classic.storage.imu", "format", &imuFmt)) {
            m_imuStoragePreferences.format =
                imuFmt.toString().trimmed().compare(QStringLiteral("sqlite"), Qt::CaseInsensitive) == 0
                    ? storage::StorageFormat::SQLite
                    : storage::StorageFormat::Csv;
        }
        if (store.readValue("classic.storage.imu", "precision", &imuPrec)) {
            m_imuStoragePreferences.precision =
                imuPrec.toString().trimmed().compare(QStringLiteral("full"), Qt::CaseInsensitive) == 0
                    ? storage::PrecisionMode::Full
                    : storage::PrecisionMode::Compact;
        }
        if (store.readValue("classic.storage.imu", "fields", &imuFields)) {
            bool ok = false;
            const int mask = imuFields.toInt(&ok);
            if (ok)
                m_imuStoragePreferences.fields =
                    storage::ImuFields(mask & storage::SupportedImuFieldMask);
        }
        if (store.readValue("classic.storage.imu", "autoName", &imuAuto))
            m_imuStoragePreferences.autoName = imuAuto.toBool();
        if (store.readValue("classic.storage.imu", "directory", &imuDir) &&
            !imuDir.toString().trimmed().isEmpty()) {
            m_imuStoragePreferences.directory = imuDir.toString().trimmed();
        }
        if (store.readValue("classic.storage.imu", "customFilePath", &imuCustom))
            m_imuStoragePreferences.customFilePath = imuCustom.toString().trimmed();
    }
    m_configurationRevision = m_calculation->selectReconstructionMethod(m_method);
}
WorkbenchModel::~WorkbenchModel() {
    m_baselineTimer.stop();
    m_replay.reset();
    m_visualization->detach();
    m_calculation.reset();
    m_protocol.reset();
}
void WorkbenchModel::initialize() {
    m_visualization->setfreshFPS(40);
    emit stateChanged();
    emit configurationChanged();
    emit dataChanged();
    if (m_method == ReconstructionMethod::ModelPreview) {
        notice(tr("就绪：可在三维显示中手动导入 STL 模型。"));
    } else if (originalGeometry() && m_modelAutoLoaded && !m_loadedModelPath.isEmpty()) {
        notice(tr("就绪：已自动加载当前算法对应模型（%1）。")
                   .arg(QFileInfo(m_loadedModelPath).fileName()));
    } else {
        notice(tr("就绪：连接设备，采样置零后加载模型。"));
    }
}

bool WorkbenchModel::loadModel(const QString &path) {
    return loadModelInternal(path, false);
}

bool WorkbenchModel::loadModelInternal(const QString &path, bool autoLoaded) {
    const QFileInfo info(path);
    const QString canonical = info.exists() ? info.canonicalFilePath() : QString();
    m_inManagedModelLoad = true;
    const bool ok = m_visualization->loadModel(path);
    m_inManagedModelLoad = false;
    if (!ok)
        return false;
    m_loadedModelPath =
        canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
    m_modelAutoLoaded = autoLoaded;
    if (m_method == ReconstructionMethod::YzxFiveIfe) loadYzxProfile();
    return true;
}

QString WorkbenchModel::configuredModelPath(ReconstructionMethod method) {
    Calculation::ReconstructionModelSettings models;
    QString error;
    if (!m_parameters.initialize(&models, &error))
        m_parameters.read(&models, false, &error);
    switch (method) {
    case ReconstructionMethod::HyyIfe:
        return models.hyyIfe;
    case ReconstructionMethod::YzxFiveIfe:
        return models.yzxFiveIfe;
    case ReconstructionMethod::Wing3FbgIfe:
        return models.wing3FbgIfe;
    case ReconstructionMethod::ImuBSpline:
        return models.imuBSpline;
    case ReconstructionMethod::ImuLagrange1m:
        return models.imuLagrange1m;
    case ReconstructionMethod::ImuQ81m:
        return models.imuQ81m;
    case ReconstructionMethod::ModelPreview:
        return {};
    }
    return QString();
}

QString WorkbenchModel::resolveModelPath(const QString &configuredPath) {
    const QString trimmed = configuredPath.trimmed();
    if (trimmed.isEmpty())
        return QString();

    const auto checkCandidate = [](const QString &candidate) -> QString {
        const QFileInfo info(candidate);
        return (info.exists() && info.isFile()) ? info.canonicalFilePath() : QString();
    };

    const QFileInfo direct(trimmed);
    if (direct.isAbsolute())
        return checkCandidate(trimmed);

    const bool bareName = !trimmed.contains('/') && !trimmed.contains('\\');
    const auto checkBaseDir = [&](const QDir &base) -> QString {
        QString hit = checkCandidate(base.filePath(trimmed));
        if (!hit.isEmpty())
            return hit;
        if (bareName) {
            hit = checkCandidate(base.filePath(QStringLiteral("data/Model/") + trimmed));
            if (!hit.isEmpty())
                return hit;
        }
        return QString();
    };

    if (!qEnvironmentVariableIsEmpty("FOSD_MODEL_ROOT"))
        return checkBaseDir(QDir(qEnvironmentVariable("FOSD_MODEL_ROOT")));

    if (qEnvironmentVariableIsSet("FOSD_CONFIG_FILE")) {
        const QFileInfo configInfo(qEnvironmentVariable("FOSD_CONFIG_FILE"));
        return checkBaseDir(configInfo.dir());
    }

    QStringList bases;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty())
        bases.append(appDir);
    bases.append(QFileInfo(config::ParameterStore::runtimePath()).dir().absolutePath());
    bases.append(QDir::currentPath());
    if (!appDir.isEmpty()) {
        QDir parent(appDir);
        for (int depth = 0; depth < 5 && parent.cdUp(); ++depth)
            bases.append(parent.absolutePath());
    }
    bases.removeDuplicates();
    for (const QString &base : bases) {
        const QString hit = checkBaseDir(QDir(base));
        if (!hit.isEmpty())
            return hit;
    }
    return QString();
}

bool WorkbenchModel::syncModelForMethod(ReconstructionMethod method) {
    const QString rawPath = configuredModelPath(method).trimmed();
    if (rawPath.isEmpty())
        return true;

    const QString resolved = resolveModelPath(rawPath);
    if (!resolved.isEmpty()) {
        if (originalGeometry() && !m_loadedModelPath.isEmpty() &&
            QString::compare(m_loadedModelPath, resolved, Qt::CaseInsensitive) == 0) {
            m_modelAutoLoaded = true;
            return true;
        }
        return loadModelInternal(resolved, true);
    }

    const bool isolatedConfig = qEnvironmentVariableIsSet("FOSD_CONFIG_FILE") &&
                                qEnvironmentVariableIsEmpty("FOSD_MODEL_ROOT");
    const bool hadAutoModel = m_modelAutoLoaded && bool(originalGeometry());
    if (hadAutoModel)
        clearModel();
    if (!isolatedConfig || hadAutoModel)
        notice(tr("模型加载失败：未找到解算算法对应的模型文件 %1").arg(rawPath));
    return false;
}
bool WorkbenchModel::attach(vtkRenderWindow *window) {
    return m_visualization->attach(window);
}
WorkbenchState WorkbenchModel::state() const {
    WorkbenchState s;
    s.hasModel = bool(originalGeometry());
    s.solving = m_solving;
    s.configurationPending = m_configurationPending;
    s.modelPending = m_modelPending;
    s.reconstructionMethod = m_method;
    s.wavelengthSource = m_protocol->wavelengthSource();
    s.yzxProfileLoaded = bool(m_yzx);
    s.yzxHasFileReference = m_yzx && !m_yzxFileZero.empty();
    s.fbgConfigured = m_method == ReconstructionMethod::YzxFiveIfe
                          ? m_yzx && !m_yzxZero.empty() : m_fbgConfigured;
    s.replay = m_replay ? m_replay->status() : replay::ReplayStatus();
    s.replaying = m_replay && m_replay->isActive();
    s.imuConnected = m_imuConnected;
    s.imuFrameAvailable = bool(m_imuFrame);
    s.imuReferenceReady = m_imuReferenceReady;
    s.imuModelSupported = Calculation::isImuMembraneMethod(m_method)
                              ? m_imuMembraneModelSupported
                              : m_imuModelSupported;
    s.display = m_running ? DisplayState::Running
                          : m_displayPaused ? DisplayState::Paused : DisplayState::Stopped;
    s.recording = m_storagePending
                      ? (m_recording ? RecordingState::Stopping : RecordingState::Starting)
                      : m_recording ? RecordingState::Recording : RecordingState::Stopped;
    s.recordingPath = m_recordingPath;
    s.recordingError = m_recordingError;
    s.recordingRows = m_recordingRows;
    s.recordingBytes = m_recordingBytes;
    s.imuRecording = m_imuStoragePending
                         ? (m_imuRecording ? RecordingState::Stopping : RecordingState::Starting)
                         : m_imuRecording ? RecordingState::Recording : RecordingState::Stopped;
    s.imuRecordingPath = m_imuRecordingPath;
    s.imuRecordingError = m_imuRecordingError;
    s.imuRecordingRows = m_imuRecordingRows;
    s.imuRecordingBytes = m_imuRecordingBytes;
    return s;
}
void WorkbenchModel::notice(const QString &s) {
    if (s != m_lastNotice) {
        m_lastNotice = s;
        emit messageChanged(s);
    }
}
void WorkbenchModel::transportState(communication::Channel c, communication::ConnectionState s) {
    m_states[int(c)] = s;
    if (s == communication::ConnectionState::Closed && m_baselineClock.isValid()) {
        m_baselineClock.invalidate();
        notice(tr("置零取消：通信已关闭"));
    }
    emit stateChanged();
}

void WorkbenchModel::frameReceived(const core::FrameSnapshotPtr &frame) {
    m_frame = frame;
    emit frameObserved(frame);
    if (!Calculation::isFbgMethod(m_method))
        return;

    const auto layout = wavelengthLayout(frame);
    if (m_method != ReconstructionMethod::YzxFiveIfe && !m_activeIdentity.isEmpty() &&
        layout != m_activeIdentity && !m_baselineClock.isValid()) {
        m_calculation->setRunning(false);
        m_solving = m_fbgSolving = false;
        m_result.reset();
        stopDisplayUpdates();
        emit stateChanged();
        notice(tr("传感器布局改变，请重新置零并启动解算"));
    }
    if (!m_baselineClock.isValid())
        return;
    
    auto data =
        frame ? std::dynamic_pointer_cast<const core::WavelengthFrame>(frame->data) : nullptr;
    QString identity = frame ? frame->protocolId + frame->source.address +
                                   QString::number(frame->source.port) +
                                   QString::number(int(frame->source.transport))
                             : QString();
    if (data)
        for (const auto &r : data->records)
            identity += QString("/%1:%2").arg(r.channel).arg(r.sensor);
    if (!data || data->records.isEmpty() || (m_baselineCount && identity != m_baselineIdentity)) {
        m_baselineClock.invalidate();
        notice(tr("置零失败：来源或传感器布局改变"));
        return;
    }
    if (frame->revision == m_baselineRevision)
        return;
    for (const auto &r : data->records)
        if (!std::isfinite(r.wavelength) || r.wavelength <= 0) {
            m_baselineClock.invalidate();
            notice(tr("置零失败：无效波长"));
            return;
        }
    if (!m_baselineCount) {
        m_baselineIdentity = identity;
        m_baselineSum.fill(0, data->records.size());
    }

    m_baselineRevision = frame->revision;
    for (int i = 0; i < data->records.size(); ++i)
        m_baselineSum[i] += data->records[i].wavelength;
    ++m_baselineCount;
    notice(tr("置零采样 %1/%2").arg(m_baselineCount).arg(m_baselineTarget));
    if (m_baselineCount == m_baselineTarget) {
        m_baselineClock.invalidate();
        if (m_method == ReconstructionMethod::YzxFiveIfe) {
            auto zero = *data;
            for (int i = 0; i < zero.records.size(); ++i)
                zero.records[i].wavelength = float(m_baselineSum[i]/m_baselineTarget);
            auto values = Calculation::YzxFiveIFE::wavelengths(zero);
            if (values.empty()) {
                notice(tr("五梁置零需要完整的 CH0/2/4/6/8 各六个测点"));
                return;
            }
            m_yzxZero = values;
            m_configurationRevision = m_calculation->setYzxProfile(m_yzx, m_yzxZero);
            clearReconstructionResult();
            emit stateChanged();
            notice(tr("五梁 30 点已置零，仅本次加载有效"));
            return;
        }
        auto c = m_configuration;
        c.strainCalibration.originalWavelength.clear();
        for (double sum : m_baselineSum)
            c.strainCalibration.originalWavelength.push_back(sum / m_baselineTarget);
        if (c.channelCalibration.channelIndices.empty()) {
            const int defaultChannels = Calculation::fbgSensorCount(m_method);
            for (int i = 0; i < qMin(defaultChannels, m_baselineSum.size()); ++i) {
                c.channelCalibration.channelIndices.push_back(i);
                c.channelCalibration.calibrationFactors.push_back(1.0);
            }
        }
        QString error;
        m_pendingIdentity = layout;
        if (!applyCalibration(c, &error)) {
            m_pendingIdentity.clear();
            notice(error);
        }
    }
}

void WorkbenchModel::imuFrameReceived(const core::FrameSnapshotPtr &frame) {
    if (!m_imuConnected || !frame || !std::dynamic_pointer_cast<const core::ImuFrame>(frame->data))
        return;
    const bool first = !m_imuFrame;
    m_imuFrame = frame;
    if (!tryCaptureImuReferenceForModel() && first)
        emit stateChanged();
}

void WorkbenchModel::imuTransportState(ConnectionState state) {
    m_imuConnected = state == ConnectionState::Connected;
    if (!m_imuConnected) {
        const bool hadReference = m_imuReferenceReady;
        m_imuMarkerTimer.stop();
        m_imuMarkerOrientations.clear();
        m_imuFrame.reset();
        m_pendingImuFrame.reset();
        m_imuReferenceReady = false;
        if (Calculation::isImuMethod(m_method) && (m_solving || hadReference)) {
            m_solving = false;
            m_calculation->setRunning(false);
            stopDisplayUpdates();
            clearReconstructionResult();
        }
    }
    emit stateChanged();
}

void WorkbenchModel::hardwareReady(const core::CalibratedDataPtr &data) {
    if (Calculation::isFbgMethod(m_method) && m_solving && !m_configurationPending &&
        data && data->sourceFrame &&
        data->sourceFrame->revision > m_runStartFrameRevision &&
        data->configurationRevision == m_configurationRevision)
        m_hardware = data;
}

void WorkbenchModel::resultReady(const core::CalculationResultPtr &result) {
    if (m_solving && !m_modelPending && !m_configurationPending && result && result->sourceFrame &&
        result->sourceFrame->revision > m_runStartFrameRevision &&
        result->modelRevision == m_modelRevision &&
        result->configurationRevision == m_configurationRevision) {
        const bool isReplayFrame =
            result->sourceFrame->protocolId.startsWith(QStringLiteral("fosd.replay."));
        if (!isReplayFrame) {
            const bool imu =
                bool(std::dynamic_pointer_cast<const core::ImuFrame>(result->sourceFrame->data));
            if (imu != Calculation::isImuMethod(m_method))
                return;
        }
        m_result = result;
        if (m_running)
            m_visualization->setResultRepository(m_calculation->dataModel());
    }
}

core::DeformationStatisticsPtr
WorkbenchModel::ensureResultStatistics(const core::CalculationResultPtr &result) const {
    if (!result)
        return {};
    const auto modelRev = result->modelRevision;
    const auto configRev = result->configurationRevision;
    const auto revision = result->revision;
    if (result->statistics && result->statistics->matchesResult(modelRev, configRev, revision))
        return result->statistics;

    const auto cache = m_visualization->statisticsCache();
    if (cache) {
        if (auto stats = cache->find(modelRev, configRev, revision))
            return stats;
    }
    if (!result->gpuDeferredPoints || !result->flatDisplacementsMm.empty() ||
        !result->compiledModel || result->nodeDofs.isEmpty())
        return {};

    // Presenters can alternate between the latest and displayed frames. Remember failed
    // reductions too, without keeping either frame alive after the UI releases it.
    m_frameReductions.erase(
        std::remove_if(m_frameReductions.begin(), m_frameReductions.end(),
                       [](const FrameReduction &entry) { return entry.frame.expired(); }),
        m_frameReductions.end());
    for (const auto &entry : m_frameReductions) {
        if (entry.frame.lock() == result)
            return entry.statistics;
    }

    auto stats = std::make_shared<core::DeformationStatistics>();
    const auto &dofs = result->nodeDofs;
    if (result->compiledModel->reduceStatisticsMm(dofs.constData(), size_t(dofs.size()), *stats)) {
        stats->resultRevision = revision;
        if (stats->matchesResult(modelRev, configRev, revision)) {
            if (cache)
                cache->store(stats);
            m_frameReductions.append(FrameReduction{result, stats});
            return stats;
        }
    }
    m_frameReductions.append(FrameReduction{result, {}});
    return {};
}

void WorkbenchModel::modelLoaded(const core::MeshGeometryPtr &geometry) {
    if (m_method == ReconstructionMethod::YzxFiveIfe) {
        m_baselineClock.invalidate();
        if (m_replay && m_replay->isActive())
            m_replay->stop();
        m_solving = false;
        m_calculation->setRunning(false);
        m_yzx.reset();
        m_configurationRevision = m_calculation->setYzxProfile({}, {});
    }
    if (!m_inManagedModelLoad) {
        m_loadedModelPath.clear();
        m_modelAutoLoaded = false;
    }
    if (!geometry || m_method == ReconstructionMethod::ModelPreview) {
        emit stateChanged();
        return;
    }
    const Calculation::ImuBSplineIFE::Settings imuSettings;
    const Calculation::ImuMembraneIFE::Settings membraneSettings;
    const auto &positions = geometry->positionsMm;
    const auto supportsMesh = [&](const auto &settings) {
        return std::all_of(positions.cbegin(), positions.cend(), [&](const auto &xyz) {
            return settings.containsXY(xyz[0], xyz[1]);
        });
    };
    m_imuModelSupported = supportsMesh(imuSettings);
    m_imuMembraneModelSupported = supportsMesh(membraneSettings);
    if (Calculation::isImuMethod(m_method)) {
        m_imuReferenceReady = false;
        m_pendingImuFrame.reset();
        const bool supportedForCapture =
            Calculation::isImuMembraneMethod(m_method) ? m_imuMembraneModelSupported : m_imuModelSupported;
        m_captureImuOnModelLoad = supportedForCapture && Calculation::isImuDisplacementMethod(m_method);
        m_solving = false;
        m_calculation->setRunning(false);
    }
    m_running = false;
    m_displayPaused = false;
    m_result.reset();
    m_modelPending = true;
    m_modelRequests.enqueue(++m_modelGeneration);
    // Until the worker acknowledges the replacement, do not apply a stale model result.
    m_visualization->setResultRepository(nullptr);
    m_calculation->setModel(*geometry);
    emit stateChanged();
}

void WorkbenchModel::modelAccepted(quint64 revision) {
    if (m_modelRequests.isEmpty())
        return;
    const auto generation = m_modelRequests.dequeue();
    if (generation != m_modelGeneration || !m_visualization->originalGeometry())
        return;
    m_modelRevision = revision;
    m_modelPending = false;
    m_visualization->setExpectedModelRevision(revision);
    if (tryCaptureImuReferenceForModel())
        return;
    if (Calculation::isImuMethod(m_method)) {
        m_solving = canSolveImu();
        m_calculation->setRunning(m_solving);
    }
    emit stateChanged();
}

void WorkbenchModel::imuMountingOrderAccepted(quint64 revision, bool changed) {
    if (!changed)
        return;
    m_imuReferenceReady = false;
    m_captureImuOnModelLoad = false;
    if (Calculation::isImuMethod(m_method)) {
        m_configurationRevision = qMax(m_configurationRevision, revision);
        if (Calculation::isImuDisplacementMethod(m_method)) {
            m_solving = false;
            stopDisplayUpdates();
            notice(tr("IMU 安装顺序已更新，请重新采集参考帧"));
        }
        clearReconstructionResult();
    }
    emit stateChanged();
}

void WorkbenchModel::configurationAccepted(quint64 revision) {
    if (m_imuReferencePending) {
        m_imuReferencePending = false;
        m_configurationPending = false;
        m_configurationRevision = revision;
        m_imuReferenceReady = m_imuConnected && bool(m_pendingImuFrame);
        m_solving = canSolveImu();
        if (m_imuReferenceReady)
            m_runStartFrameRevision = m_pendingImuFrame->revision;
        m_pendingImuFrame.reset();
        clearReconstructionResult();
        m_calculation->setRunning(m_solving);
        if (tryCaptureImuReferenceForModel())
            return;
        emit stateChanged();
        if (m_imuReferenceReady)
            notice(tr("IMU 参考帧已生效，等待后续重构数据"));
        return;
    }
    m_fbgConfigured = true;
    m_configuration = m_pendingConfiguration;
    QString savedError;
    if (!m_pendingIdentity.isEmpty()) {
        m_activeIdentity = m_pendingIdentity;
        m_pendingIdentity.clear();
        config::IniConfigStore store(config::ParameterStore::runtimePath());
        QString error;
        if (!store.writeValue("classic.baseline", "identity", m_activeIdentity, &error))
            savedError = error;
    }
    m_configurationRevision = revision;
    m_configurationPending = false;
    emit configurationChanged();
    emit configurationApplied(revision);
    emit stateChanged();
    notice(savedError.isEmpty() ? tr("解算配置已生效并保存到 INI")
                                : tr("基线已生效，身份保存失败：%1").arg(savedError));
}

bool WorkbenchModel::applyCalibration(const Calculation::CalculationConfiguration &configuration,
                                      QString *error) {
    if (!Calculation::isFbgMethod(m_method)) {
        if (error)
            *error = tr("请切换到 FBG 解算模式后设置波长标定");
        return false;
    }
    if (m_configurationPending) {
        if (error)
            *error = tr("上一项解算配置仍在提交中");
        return false;
    }
    const auto expected = static_cast<size_t>(Calculation::fbgSensorCount(m_method));
    if (configuration.strainCalibration.originalWavelength.size() != expected ||
        configuration.channelCalibration.channelIndices.size() != expected) {
        if (error)
            *error = tr("当前算法需要 %1 路传感器标定").arg(static_cast<int>(expected));
        return false;
    }
    Calculation::StrainCalibration validation;
    validation.setCalibrationStrainData(configuration.strainCalibration);
    validation.setCalibrationChannelData(configuration.channelCalibration);
    if (!validation.checkPara()) {
        if (error)
            *error = validation.lastError();
        return false;
    }
    m_pendingConfiguration = configuration;
    m_configurationPending = true;
    m_result.reset();
    m_visualization->setResultRepository(nullptr);
    m_calculation->setConfiguration(configuration);
    emit stateChanged();
    return true;
}

bool WorkbenchModel::baseline(QString *error) {
    if (m_replay && m_replay->isActive()) {
        if (error) *error = tr("请先停止回放后再置零");
        return false;
    }
    if (m_method == ReconstructionMethod::YzxFiveIfe && !m_yzx) {
        if (error) *error = tr("请加载匹配的五梁模型后再置零");
        return false;
    }
    if (!Calculation::isFbgMethod(m_method)) {
        if (error)
            *error = tr("请切换到 FBG 解算模式后进行波长置零");
        return false;
    }
    if (m_baselineClock.isValid() || m_configurationPending) {
        if (error)
            *error = tr("请等待当前置零或配置提交完成");
        return false;
    }
    if (!m_frame) {
        if (error)
            *error = tr("尚未接收到波长帧");
        return false;
    }
    config::IniConfigStore store(config::ParameterStore::runtimePath());
    config::ConfigSection sampling;
    if (!store.ensureModule("classic.baseline", {{"sampleCount", 20}, {"timeoutMs", 10000}},
                            error) ||
        !store.readModule("classic.baseline", &sampling, error))
        return false;
    bool countOk = false, timeoutOk = false;
    const int count = sampling.value("sampleCount").toInt(&countOk);
    const int timeout = sampling.value("timeoutMs").toInt(&timeoutOk);
    if (!countOk || count < 1 || count > 10000 || !timeoutOk || timeout < 100 ||
        timeout > 3600000) {
        if (error)
            *error = tr("置零配置无效：sampleCount应为1～10000，timeoutMs应为100～3600000");
        return false;
    }
    m_baselineTarget = count;
    m_baselineTimeout = timeout;
    m_baselineCount = 0;
    m_baselineRevision = 0;
    m_baselineSum.clear();
    m_baselineIdentity.clear();
    m_baselineClock.start();
    if (error)
        *error = tr("开始采样置零：等待%1个有效帧").arg(m_baselineTarget);
    return true;
}

void WorkbenchModel::calculationError(const Calculation::CalculationError &error) {
    if (m_replay && m_replay->isPlaying() && error.operation == QStringLiteral("replay")) {
        m_replay->pause();
        stopDisplayUpdates();
    }
    if (error.operation == "configuration") {
        m_configurationPending = false;
        m_pendingIdentity.clear();
        if (m_imuReferencePending) {
            m_imuReferencePending = false;
            m_pendingImuFrame.reset();
            m_solving = canSolveImu();
            m_calculation->setRunning(m_solving);
        }
    }
    if (error.operation == "model" && !m_modelRequests.isEmpty()) {
        if (m_modelRequests.dequeue() == m_modelGeneration) {
            m_modelPending = false;
            m_captureImuOnModelLoad = false;
        }
    }
    emit stateChanged();
    notice(tr("解算失败（%1）：%2").arg(error.operation, error.message));
}

void WorkbenchModel::storageError(const storage::StorageError &error) {
    m_recording = false;
    m_storagePending = false;
    m_recordingError = tr("解调仪存储失败（%1）：%2").arg(error.operation, error.message);
    emit stateChanged();
    notice(m_recordingError);
}

void WorkbenchModel::storageStarted(const QString &session) {
    qCInfo(fosdStorage) << "storage started" << session;
    m_storagePending = false;
    m_recording = true;
    emit stateChanged();
    notice(tr("解调仪存储已启动：%1").arg(session));
}

void WorkbenchModel::storageStopped() {
    qCInfo(fosdStorage) << "storage stopped";
    m_recording = false;
    m_storagePending = false;
    emit stateChanged();
    notice(tr("解调仪存储已停止"));
}

void WorkbenchModel::imuStorageError(const storage::StorageError &error) {
    m_imuRecording = false;
    m_imuStoragePending = false;
    m_imuRecordingError = tr("IMU 存储失败（%1）：%2").arg(error.operation, error.message);
    emit stateChanged();
    notice(m_imuRecordingError);
}

void WorkbenchModel::imuStorageStarted(const QString &session) {
    qCInfo(fosdStorage) << "imu storage started" << session;
    m_imuStoragePending = false;
    m_imuRecording = true;
    emit stateChanged();
    notice(tr("IMU 存储已启动：%1").arg(session));
}

void WorkbenchModel::imuStorageStopped() {
    qCInfo(fosdStorage) << "imu storage stopped";
    m_imuRecording = false;
    m_imuStoragePending = false;
    emit stateChanged();
    notice(tr("IMU 存储已停止"));
}
QString WorkbenchModel::defaultDesktopDirectory() {
    QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (desktop.trimmed().isEmpty())
        desktop = QDir::homePath();
    return QDir::toNativeSeparators(desktop);
}

QString WorkbenchModel::generateTimestampFileName(storage::StorageFormat format,
                                                  const QDateTime &at, const QString &prefix) {
    const QString ext = format == storage::StorageFormat::SQLite ? QStringLiteral("sqlite")
                                                                 : QStringLiteral("csv");
    return QStringLiteral("%1_%2.%3")
        .arg(prefix, at.toString(QStringLiteral("yyyyMMdd_HHmmss")), ext);
}

bool WorkbenchModel::setStoragePreferences(const StoragePreferences &preferences, QString *error) {
    if (m_recording || m_storagePending) {
        if (error)
            *error = tr("正在写入解调仪数据时无法修改保存配置");
        return false;
    }
    StoragePreferences normalized = preferences;
    normalized.directory = normalized.directory.trimmed();
    if (normalized.directory.isEmpty())
        normalized.directory = defaultDesktopDirectory();
    normalized.customFilePath = normalized.customFilePath.trimmed();
    normalized.fields &= storage::SupportedInterrogatorFieldMask;

    config::IniConfigStore store(config::ParameterStore::runtimePath());
    const QString fmtText = normalized.format == storage::StorageFormat::SQLite
                                ? QStringLiteral("sqlite")
                                : QStringLiteral("csv");
    const QString precText = normalized.precision == storage::PrecisionMode::Full
                                 ? QStringLiteral("full")
                                 : QStringLiteral("compact");
    if (!store.writeValue("classic.storage.interrogator", "format", fmtText, error) ||
        !store.writeValue("classic.storage.interrogator", "precision", precText, error) ||
        !store.writeValue("classic.storage.interrogator", "fields", int(normalized.fields), error) ||
        !store.writeValue("classic.storage.interrogator", "autoName", normalized.autoName, error) ||
        !store.writeValue("classic.storage.interrogator", "directory", normalized.directory, error) ||
        !store.writeValue("classic.storage.interrogator", "customFilePath", normalized.customFilePath, error)) {
        return false;
    }
    m_storagePreferences = normalized;
    emit stateChanged();
    return true;
}

bool WorkbenchModel::setImuStoragePreferences(const ImuStoragePreferences &preferences,
                                              QString *error) {
    if (m_imuRecording || m_imuStoragePending) {
        if (error)
            *error = tr("正在写入 IMU 数据时无法修改保存配置");
        return false;
    }
    ImuStoragePreferences normalized = preferences;
    normalized.directory = normalized.directory.trimmed();
    if (normalized.directory.isEmpty())
        normalized.directory = defaultDesktopDirectory();
    normalized.customFilePath = normalized.customFilePath.trimmed();
    normalized.fields &= storage::SupportedImuFieldMask;

    config::IniConfigStore store(config::ParameterStore::runtimePath());
    const QString fmtText = normalized.format == storage::StorageFormat::SQLite
                                ? QStringLiteral("sqlite")
                                : QStringLiteral("csv");
    const QString precText = normalized.precision == storage::PrecisionMode::Full
                                 ? QStringLiteral("full")
                                 : QStringLiteral("compact");
    if (!store.writeValue("classic.storage.imu", "format", fmtText, error) ||
        !store.writeValue("classic.storage.imu", "precision", precText, error) ||
        !store.writeValue("classic.storage.imu", "fields", int(normalized.fields), error) ||
        !store.writeValue("classic.storage.imu", "autoName", normalized.autoName, error) ||
        !store.writeValue("classic.storage.imu", "directory", normalized.directory, error) ||
        !store.writeValue("classic.storage.imu", "customFilePath", normalized.customFilePath, error)) {
        return false;
    }
    m_imuStoragePreferences = normalized;
    emit stateChanged();
    return true;
}

bool WorkbenchModel::startStorage(const QString &path, QString *error) {
    if (m_replay && m_replay->isActive()) {
        if (error)
            *error = tr("回放期间禁止开启存储录制");
        return false;
    }
    if (m_recording || m_storagePending) {
        if (error)
            *error = tr("已有解调仪存储会话正在运行");
        return false;
    }
    const storage::InterrogatorFields selectedFields =
        m_storagePreferences.fields & storage::SupportedInterrogatorFieldMask;
    QString resolvedPath = path.trimmed();
    storage::StorageFormat resolvedFormat = m_storagePreferences.format;
    if (resolvedPath.isEmpty()) {
        if (m_storagePreferences.autoName) {
            QString dir = m_storagePreferences.directory.trimmed();
            if (dir.isEmpty())
                dir = defaultDesktopDirectory();
            resolvedPath = QDir(dir).filePath(
                generateTimestampFileName(resolvedFormat, QDateTime::currentDateTime(),
                                          QStringLiteral("fosd_interrogator")));
        } else {
            resolvedPath = m_storagePreferences.customFilePath.trimmed();
        }
    }
    if (resolvedPath.isEmpty()) {
        if (error)
            *error = tr("请选择输出文件");
        return false;
    }
    const auto suffix = QFileInfo(resolvedPath).suffix().toLower();
    if (suffix != "csv" && suffix != "db" && suffix != "sqlite") {
        if (error)
            *error = tr("请使用 .csv、.sqlite 或 .db 扩展名");
        return false;
    }
    resolvedFormat =
        suffix == "csv" ? storage::StorageFormat::Csv : storage::StorageFormat::SQLite;
    storage::InterrogatorStorageConfig configuration;
    configuration.path = QDir::toNativeSeparators(resolvedPath);
    configuration.format = resolvedFormat;
    configuration.precision = m_storagePreferences.precision;
    configuration.fields = selectedFields;
    m_recordingPath = configuration.path;
    m_recordingError.clear();
    m_recordingRows = 0;
    m_recordingBytes = -1;
    m_storagePending = true;
    emit stateChanged();
    m_calculation->interrogatorStorage().start(configuration);
    return true;
}

bool WorkbenchModel::startImuStorage(const QString &path, QString *error) {
    if (m_replay && m_replay->isActive()) {
        if (error)
            *error = tr("回放期间禁止开启存储录制");
        return false;
    }
    if (m_imuRecording || m_imuStoragePending) {
        if (error)
            *error = tr("已有 IMU 存储会话正在运行");
        return false;
    }
    const storage::ImuFields selectedFields =
        m_imuStoragePreferences.fields & storage::SupportedImuFieldMask;
    QString resolvedPath = path.trimmed();
    storage::StorageFormat resolvedFormat = m_imuStoragePreferences.format;
    if (resolvedPath.isEmpty()) {
        if (m_imuStoragePreferences.autoName) {
            QString dir = m_imuStoragePreferences.directory.trimmed();
            if (dir.isEmpty())
                dir = defaultDesktopDirectory();
            resolvedPath = QDir(dir).filePath(
                generateTimestampFileName(resolvedFormat, QDateTime::currentDateTime(),
                                          QStringLiteral("fosd_imu")));
        } else {
            resolvedPath = m_imuStoragePreferences.customFilePath.trimmed();
        }
    }
    if (resolvedPath.isEmpty()) {
        if (error)
            *error = tr("请选择 IMU 输出文件");
        return false;
    }
    const auto suffix = QFileInfo(resolvedPath).suffix().toLower();
    if (suffix != "csv" && suffix != "db" && suffix != "sqlite") {
        if (error)
            *error = tr("请使用 .csv、.sqlite 或 .db 扩展名");
        return false;
    }
    resolvedFormat =
        suffix == "csv" ? storage::StorageFormat::Csv : storage::StorageFormat::SQLite;
    storage::ImuStorageConfig configuration;
    configuration.path = QDir::toNativeSeparators(resolvedPath);
    configuration.format = resolvedFormat;
    configuration.precision = m_imuStoragePreferences.precision;
    configuration.fields = selectedFields;
    m_imuRecordingPath = configuration.path;
    m_imuRecordingError.clear();
    m_imuRecordingRows = 0;
    m_imuRecordingBytes = -1;
    m_imuStoragePending = true;
    emit stateChanged();
    m_calculation->imuStorage().start(configuration);
    return true;
}
bool WorkbenchModel::sendSerialCommand(const QString &command, QString *error) {
    auto bytes = command.toUtf8();
    while (bytes.endsWith('\r') || bytes.endsWith('\n'))
        bytes.chop(1);
    if (bytes.trimmed().isEmpty()) {
        if (error)
            *error = tr("请输入串口发送指令");
        return false;
    }
    if (m_states[int(Channel::Serial)] != ConnectionState::Connected) {
        if (error)
            *error = tr("请先打开串口");
        return false;
    }
    bytes.append("\r\n");
    m_protocol->communication().send(Channel::Serial, bytes);
    return true;
}

bool WorkbenchModel::loadCalibration(QString *error) {
    Calculation::CalculationConfiguration c;
    return m_parameters.read(&c, true, error) && applyCalibration(c, error);
}

bool WorkbenchModel::canSolveImu() const {
    if (Calculation::isImuMembraneMethod(m_method))
        return m_imuMembraneModelSupported && m_imuReferenceReady;
    return m_imuModelSupported && m_imuReferenceReady;
}

bool WorkbenchModel::setReconstructionMethod(ReconstructionMethod method, QString *error) {
    if (method == m_method)
        return true;
    if (m_configurationPending) {
        if (error)
            *error = tr("请等待当前解算配置提交完成");
        return false;
    }
    m_baselineClock.invalidate();
    m_calculation->setRunning(false);
    if (m_replay && m_replay->isActive())
        m_replay->stop();
    if (m_method == ReconstructionMethod::YzxFiveIfe) {
        m_yzx.reset();
        m_calculation->setYzxProfile({}, {});
    }
    stopDisplayUpdates();
    m_configurationRevision = m_calculation->selectReconstructionMethod(method);
    const bool wasImu = Calculation::isImuMethod(m_method);
    const bool wasPreview = m_method == ReconstructionMethod::ModelPreview;
    m_method = method;
    m_captureImuOnModelLoad = false;
    if (method == ReconstructionMethod::ModelPreview) {
        m_solving = false;
        clearModel();
        return true;
    }
    if (wasPreview && originalGeometry())
        clearModel();
    const bool imu = Calculation::isImuMethod(m_method);
    if (wasPreview || imu != wasImu)
        setKeyPointShape(imu ? visualization::KeyPointShape::Cube : visualization::KeyPointShape::Sphere);
    if (method == ReconstructionMethod::YzxFiveIfe) {
        m_solving = false;
        clearReconstructionResult();
        if (syncModelForMethod(method) && originalGeometry() && !m_yzx && !m_modelPending)
            loadYzxProfile();
        emit stateChanged();
        return true;
    }
    if (Calculation::isFbgMethod(method) && method != ReconstructionMethod::YzxFiveIfe &&
        !m_fbgConfigured) {
        const auto expected = static_cast<size_t>(Calculation::fbgSensorCount(method));
        if (m_configuration.strainCalibration.originalWavelength.size() != expected) {
            m_configuration.strainCalibration.originalWavelength.clear();
            m_configuration.channelCalibration = {};
        }
        if (loadCalibration()) {
            config::IniConfigStore store(config::ParameterStore::runtimePath());
            QVariant identity;
            if (store.readValue("classic.baseline", "identity", &identity))
                m_activeIdentity = identity.toString();
        }
    }
    const auto latest = (imu ? m_protocol->imuDataModel() : m_protocol->dataModel())->latest();
    if (!imu && latest && !m_activeIdentity.isEmpty() && wavelengthLayout(latest) != m_activeIdentity)
        m_fbgSolving = false;
    m_runStartFrameRevision = latest ? latest->revision : 0;
    m_solving = imu ? canSolveImu() && !m_modelPending : m_fbgSolving;
    clearReconstructionResult();
    m_calculation->setRunning(m_solving);
    syncModelForMethod(m_method);
    emit stateChanged();
    return true;
}

bool WorkbenchModel::setWavelengthSource(protocol::WavelengthSource source, QString *error) {
    if (source == m_protocol->wavelengthSource())
        return true;
    config::IniConfigStore store(config::ParameterStore::runtimePath());
    const QString value = source == protocol::WavelengthSource::Serial
                              ? QStringLiteral("serial")
                              : QStringLiteral("network");
    if (!store.writeValue("classic.connection", "dataSource", value, error))
        return false;
    if (m_baselineClock.isValid()) {
        m_baselineClock.invalidate();
        notice(tr("置零取消：已切换波长数据驱动源"));
    }
    m_protocol->setWavelengthSource(source);
    m_frame.reset();
    if (Calculation::isFbgMethod(m_method) && !(m_replay && m_replay->isActive()))
        clearReconstructionResult();
    emit stateChanged();
    emit dataChanged();
    return true;
}

bool WorkbenchModel::captureImuReference(QString *error) {
    if (!Calculation::isImuDisplacementMethod(m_method) || m_configurationPending || !m_imuFrame) {
        if (error)
            *error = tr("请选择支持参考帧的 IMU 位移方案，等待完整采集帧和当前配置提交完成");
        return false;
    }
    m_captureImuOnModelLoad = false;
    m_imuReferencePending = m_configurationPending = true;
    m_pendingImuFrame = m_imuFrame;
    m_solving = false;
    m_calculation->setRunning(false);
    stopDisplayUpdates();
    m_calculation->setImuReference(m_pendingImuFrame);
    emit stateChanged();
    return true;
}

bool WorkbenchModel::tryCaptureImuReferenceForModel() {
    return m_captureImuOnModelLoad && !m_modelPending && captureImuReference();
}

bool WorkbenchModel::setCalculationRunning(bool enabled, QString *error) {
    if (enabled && m_method == ReconstructionMethod::ModelPreview) {
        if (error)
            *error = tr("请先选择解算方法");
        return false;
    }
    const bool imu = Calculation::isImuMethod(m_method);
    if (enabled && (m_configurationPending || !(imu ? canSolveImu() : state().fbgConfigured))) {
        if (error)
            *error = imu ? tr("请先导入 IMU 重构域内的模型并采集参考帧")
                         : tr("请先完成置零或读取有效配置");
        return false;
    }
    if (m_replay && m_replay->isActive())
        m_replay->stop();
    m_solving = enabled;
    if (Calculation::isFbgMethod(m_method) && m_method != ReconstructionMethod::YzxFiveIfe)
        m_fbgSolving = enabled;
    if (enabled) {
        const auto latest = (imu ? m_protocol->imuDataModel() : m_protocol->dataModel())->latest();
        m_runStartFrameRevision = latest ? latest->revision : 0;
    }
    m_calculation->setRunning(enabled);
    if (!enabled) {
        m_result.reset();
        stopDisplayUpdates();
    }
    emit stateChanged();
    return true;
}
bool WorkbenchModel::canStartDisplay() const {
    if (m_replay && m_replay->isLoaded() && originalGeometry() && !m_modelPending &&
        !m_configurationPending)
        return true;
    return m_solving && originalGeometry() && !m_modelPending && !m_configurationPending &&
           (!Calculation::isImuMethod(m_method) || (m_imuFrame && canSolveImu()));
}

bool WorkbenchModel::setDisplayState(DisplayState state, QString *error) {
    if (m_replay && m_replay->isActive()) {
        if (state == DisplayState::Running)
            return playReplay(error);
        if (state == DisplayState::Paused) {
            pauseReplay();
            return true;
        }
        stopReplay();
        return true;
    }
    if (state != DisplayState::Stopped && m_method == ReconstructionMethod::ModelPreview) {
        if (error)
            *error = tr("模型预览仅显示原始模型");
        return false;
    }
    if (!originalGeometry()) {
        if (error)
            *error = tr("请先载入模型");
        return false;
    }
    if (state == DisplayState::Running && !canStartDisplay()) {
        if (error) {
            if (m_modelPending || m_configurationPending)
                *error = tr("请等待模型和解算配置就绪");
            else if (Calculation::isImuMethod(m_method))
                *error = tr("请先导入 IMU 重构域内的模型并采集参考帧");
            else
                *error = tr("请先在解调仪采集页开始解算");
        }
        return false;
    }
    if (state == DisplayState::Paused && !m_running)
        return false;
    m_running = state == DisplayState::Running;
    m_displayPaused = state == DisplayState::Paused;
    m_visualization->setResultRepository(m_running && !m_modelPending && !m_configurationPending &&
                                                 m_result
                                             ? m_calculation->dataModel()
                                             : nullptr);
    emit stateChanged();
    return true;
}

bool WorkbenchModel::loadReplay(const QString &path, QString *error) {
    if (m_recording || m_storagePending || m_imuRecording || m_imuStoragePending) {
        if (error)
            *error = tr("请先停止存储录制后再启动回放");
        return false;
    }
    if (m_baselineClock.isValid()) {
        m_baselineClock.invalidate();
        notice(tr("已取消置零并打开回放文件"));
    }
    if (!m_replay->load(path, error))
        return false;
    const auto &meta = m_replay->meta();
    m_calculation->setRunning(false);
    m_runStartFrameRevision = 0;
    m_solving = true;
    if (meta.kind == replay::ReplaySourceKind::Imu &&
        Calculation::isImuDisplacementMethod(m_method) && !m_imuReferenceReady) {
        notice(tr("提示：当前 IMU 位移算法尚未设置参考帧，将仅回放姿态标记；如需无参考曲面重构请切换至 IMU B-Spline 曲面"));
    } else if (meta.kind == replay::ReplaySourceKind::Interrogator &&
               !meta.algorithmId.isEmpty() &&
               !m_calculation->activeAlgorithmId().isEmpty() &&
               meta.algorithmId != m_calculation->activeAlgorithmId() &&
               !meta.hasStrain && !meta.hasWavelength) {
        notice(tr("提示：回放文件仅含节点自由度（%1），请切换到对应预设后再播放")
                   .arg(meta.algorithmId));
    }
    if (originalGeometry() && !m_modelPending) {
        m_running = true;
        m_displayPaused = false;
        m_replay->dispatchCurrentFrame();
    }
    emit stateChanged();
    emit dataChanged();
    return true;
}

void WorkbenchModel::unloadReplay() {
    if (!m_replay)
        return;
    m_replay->unload();
    m_solving = false;
    stopDisplayUpdates();
    clearReconstructionResult();
    emit stateChanged();
}

bool WorkbenchModel::playReplay(QString *error) {
    if (m_recording || m_storagePending || m_imuRecording || m_imuStoragePending) {
        if (error)
            *error = tr("请先停止存储录制后再启动回放");
        return false;
    }
    if (!m_replay || !m_replay->isLoaded()) {
        if (error)
            *error = tr("请先打开回放文件");
        return false;
    }
    m_calculation->setRunning(false);
    m_runStartFrameRevision = 0;
    m_solving = true;
    if (originalGeometry() && !m_modelPending) {
        m_running = true;
        m_displayPaused = false;
    }
    const bool ok = m_replay->play(error);
    if (!ok) {
        m_solving = false;
        stopDisplayUpdates();
    }
    emit stateChanged();
    return ok;
}

void WorkbenchModel::pauseReplay() {
    if (!m_replay)
        return;
    m_replay->pause();
    m_running = false;
    m_displayPaused = true;
    emit stateChanged();
}

bool WorkbenchModel::toggleReplayPlayPause(QString *error) {
    if (m_replay && m_replay->isPlaying()) {
        pauseReplay();
        return true;
    }
    return playReplay(error);
}

void WorkbenchModel::stopReplay() {
    qCInfo(fosdReplay) << "replay stopped";
    if (!m_replay)
        return;
    m_replay->stop();
    m_solving = false;
    stopDisplayUpdates();
    clearReconstructionResult();
    emit stateChanged();
}

bool WorkbenchModel::stepReplay(qint64 deltaFrames, QString *error) {
    if (m_recording || m_storagePending || m_imuRecording || m_imuStoragePending) {
        if (error)
            *error = tr("请先停止存储录制后再启动回放");
        return false;
    }
    if (!m_replay || !m_replay->isLoaded()) {
        if (error)
            *error = tr("请先打开回放文件");
        return false;
    }
    m_calculation->setRunning(false);
    m_runStartFrameRevision = 0;
    m_solving = true;
    if (originalGeometry() && !m_modelPending) {
        m_running = true;
        m_displayPaused = false;
    }
    return m_replay->stepBy(deltaFrames, error);
}

bool WorkbenchModel::seekReplayFrame(qint64 index, QString *error) {
    if (m_recording || m_storagePending || m_imuRecording || m_imuStoragePending) {
        if (error)
            *error = tr("请先停止存储录制后再启动回放");
        return false;
    }
    if (!m_replay || !m_replay->isLoaded()) {
        if (error)
            *error = tr("请先打开回放文件");
        return false;
    }
    m_calculation->setRunning(false);
    m_runStartFrameRevision = 0;
    m_solving = true;
    if (originalGeometry() && !m_modelPending) {
        m_running = true;
        m_displayPaused = false;
    }
    return m_replay->seekToFrame(index, error);
}

void WorkbenchModel::setReplayMode(replay::ReplayMode mode) {
    if (m_replay)
        m_replay->setMode(mode);
}

void WorkbenchModel::setReplaySpeed(double speed) {
    if (m_replay)
        m_replay->setSpeed(speed);
}

void WorkbenchModel::setReplayLoop(bool loop) {
    if (m_replay)
        m_replay->setLoop(loop);
}

void WorkbenchModel::stopDisplayUpdates() {
    m_running = false;
    m_displayPaused = false;
    m_visualization->setResultRepository(nullptr);
}

void WorkbenchModel::clearReconstructionResult() {
    m_result.reset();
    m_visualization->setResultRepository(nullptr);
    m_visualization->resetDeformation();
    emit dataChanged();
}
bool WorkbenchModel::setRecording(bool enabled, const QString &path, QString *error) {
    if (enabled && m_replay && m_replay->isActive()) {
        if (error) *error = tr("回放期间禁止开启存储录制");
        return false;
    }
    if (m_storagePending) {
        if (error)
            *error = tr("请等待解调仪保存操作完成");
        return false;
    }
    if (enabled)
        return startStorage(path, error);
    if (m_recording) {
        m_storagePending = true;
        emit stateChanged();
        m_calculation->interrogatorStorage().stop();
    }
    return true;
}

bool WorkbenchModel::setImuRecording(bool enabled, const QString &path, QString *error) {
    if (enabled && m_replay && m_replay->isActive()) {
        if (error) *error = tr("回放期间禁止开启存储录制");
        return false;
    }
    if (m_imuStoragePending) {
        if (error)
            *error = tr("请等待 IMU 保存操作完成");
        return false;
    }
    if (enabled)
        return startImuStorage(path, error);
    if (m_imuRecording) {
        m_imuStoragePending = true;
        emit stateChanged();
        m_calculation->imuStorage().stop();
    }
    return true;
}
void WorkbenchModel::clearModel() {
    if (m_replay && m_replay->isActive())
        m_replay->stop();
    if (m_method == ReconstructionMethod::YzxFiveIfe) {
        m_calculation->setRunning(false);
        m_solving = false;
        m_yzx.reset();
        m_configurationRevision = m_calculation->setYzxProfile({}, {});
    }
    m_loadedModelPath.clear();
    m_modelAutoLoaded = false;
    m_visualization->setResultRepository(nullptr);
    m_visualization->unloadModel();
    m_calculation->clearModel();
    m_result.reset();
    m_modelRevision = 0;
    m_modelPending = false;
    m_imuModelSupported = false;
    m_imuMembraneModelSupported = false;
    m_captureImuOnModelLoad = false;
    if (Calculation::isImuMethod(m_method)) {
        m_pendingImuFrame.reset();
        m_solving = false;
        m_calculation->setRunning(false);
    }
    m_running = false;
    m_displayPaused = false;
    ++m_modelGeneration;
    emit stateChanged();
    emit dataChanged();
}
void WorkbenchModel::resetDeformation() {
    m_visualization->resetDeformation();
    setDisplayState(DisplayState::Stopped);
    emit dataChanged();
}

} // namespace application
} // namespace fosd
