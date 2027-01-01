#pragma once
#include "core/models/CalculationResult.h"
#include "core/models/MeshGeometry.h"
#include "protocol/ProtocolControl.h"
#include "calculation/CalculationControl.h"
#include "replay/ReplayControl.h"
#include "visualization/VisualizationControl.h"
#include "config/ParameterStore.h"
#include <QDateTime>
#include <QTimer>
#include <QElapsedTimer>
#include <QQueue>
namespace fosd {
namespace application {
enum class DisplayState { Stopped, Running, Paused };
enum class RecordingState { Stopped, Starting, Recording, Stopping };
struct StoragePreferences {
    storage::StorageFormat format = storage::StorageFormat::Csv;
    storage::PrecisionMode precision = storage::PrecisionMode::Compact;
    storage::InterrogatorFields fields = storage::InterrogatorField::Source |
                                         storage::InterrogatorField::Wavelength |
                                         storage::InterrogatorField::Strain |
                                         storage::InterrogatorField::NodeDof;
    bool autoName = true;
    QString directory;
    QString customFilePath;
};
struct ImuStoragePreferences {
    storage::StorageFormat format = storage::StorageFormat::Csv;
    storage::PrecisionMode precision = storage::PrecisionMode::Compact;
    storage::ImuFields fields = storage::ImuField::Address | storage::ImuField::Quaternion;
    bool autoName = true;
    QString directory;
    QString customFilePath;
};
struct DisplayedPointImportResult {
    int importedCount = 0;
    int modelPointCount = 0;
    int pickedPointCount = 0;
    int externalPointCount = 0;
};
struct WorkbenchState {
    bool hasModel = false, solving = false, configurationPending = false, modelPending = false;
    bool fbgConfigured = false, imuConnected = false, imuFrameAvailable = false, imuReferenceReady = false;
    bool imuModelSupported = false, replaying = false;
    bool yzxProfileLoaded = false, yzxHasFileReference = false;
    replay::ReplayStatus replay;
    Calculation::ReconstructionMethod reconstructionMethod = Calculation::ReconstructionMethod::ModelPreview;
    protocol::WavelengthSource wavelengthSource = protocol::WavelengthSource::Network;
    DisplayState display = DisplayState::Stopped;
    RecordingState recording = RecordingState::Stopped;
    QString recordingPath, recordingError;
    quint64 recordingRows = 0;
    qint64 recordingBytes = -1;
    RecordingState imuRecording = RecordingState::Stopped;
    QString imuRecordingPath, imuRecordingError;
    quint64 imuRecordingRows = 0;
    qint64 imuRecordingBytes = -1;
};

// GUI-thread business coordinator. No widget identifiers or presentation maps.
class WorkbenchModel final : public QObject {
    Q_OBJECT
  public:
    explicit WorkbenchModel(QObject *parent = nullptr);
    ~WorkbenchModel() override;
    void initialize();
    bool attach(vtkRenderWindow *window);
    WorkbenchState state() const;
    const Calculation::CalculationConfiguration &configuration() const {
        return m_configuration;
    }
    core::FrameSnapshotPtr frame() const {
        return m_frame;
    }
    core::CalibratedDataPtr hardware() const {
        return m_hardware;
    }
    core::CalculationResultPtr result() const {
        return m_result;
    }
    core::CalculationResultPtr displayedResult() const { return m_visualization->displayedResult(); }
    communication::ConnectionState connectionState(communication::Channel c) const {
        return m_states[int(c)];
    }

    bool applyCalibration(const Calculation::CalculationConfiguration &, QString *error = nullptr);
    int calibrationSensorCount() const {
        return Calculation::fbgSensorCount(m_method);
    }
    bool loadCalibration(QString *error = nullptr);
    bool baseline(QString *error = nullptr);
    bool setCalculationRunning(bool enabled, QString *error = nullptr);
    bool setReconstructionMethod(Calculation::ReconstructionMethod method, QString *error = nullptr);
    bool setWavelengthSource(protocol::WavelengthSource source, QString *error = nullptr);
    protocol::WavelengthSource wavelengthSource() const {
        return m_protocol->wavelengthSource();
    }
    replay::ReplayControl &replay() { return *m_replay; }
    const replay::ReplayControl &replay() const { return *m_replay; }
    bool loadReplay(const QString &path, QString *error = nullptr);
    void unloadReplay();
    bool playReplay(QString *error = nullptr);
    void pauseReplay();
    bool toggleReplayPlayPause(QString *error = nullptr);
    void stopReplay();
    bool stepReplay(qint64 deltaFrames, QString *error = nullptr);
    bool seekReplayFrame(qint64 index, QString *error = nullptr);
    void setReplayMode(replay::ReplayMode mode);
    void setReplaySpeed(double speed);
    void setReplayLoop(bool loop);
    bool captureImuReference(QString *error = nullptr);
    bool canStartDisplay() const;
    bool setDisplayState(DisplayState state, QString *error = nullptr);
    bool setRecording(bool enabled, const QString &path, QString *error = nullptr);
    bool setImuRecording(bool enabled, const QString &path, QString *error = nullptr);
    StoragePreferences storagePreferences() const { return m_storagePreferences; }
    bool setStoragePreferences(const StoragePreferences &preferences, QString *error = nullptr);
    ImuStoragePreferences imuStoragePreferences() const { return m_imuStoragePreferences; }
    bool setImuStoragePreferences(const ImuStoragePreferences &preferences, QString *error = nullptr);
    static QString defaultDesktopDirectory();
    static QString generateTimestampFileName(storage::StorageFormat format,
                                             const QDateTime &at = QDateTime::currentDateTime(),
                                             const QString &prefix = QStringLiteral("fosd_data"));
    bool sendSerialCommand(const QString &, QString *error = nullptr);
    void openSerial(const communication::SerialConfig &c) {
        m_protocol->communication().openSerial(c);
    }
    void openUdp(const communication::UdpConfig &c) {
        m_protocol->communication().openUdp(c);
    }
    void openTcp(const communication::TcpConfig &c) {
        m_protocol->communication().openTcp(c);
    }
    void closeChannel(communication::Channel c) {
        m_protocol->communication().close(c);
    }
    void send(communication::Channel c, const QByteArray &bytes,
              const communication::Endpoint &peer = {}) {
        m_protocol->communication().send(c, bytes, peer);
    }
    bool loadModel(const QString &path);
    QString loadedModelPath() const { return m_loadedModelPath; }
    bool isModelAutoLoaded() const { return m_modelAutoLoaded; }
    QString configuredModelPath(Calculation::ReconstructionMethod method);
    static QString resolveModelPath(const QString &configuredPath);

    void clearModel();
    bool selectAllKeyPoints();
    bool addKeyPoint(vtkIdType id);
    bool removeKeyPoint(vtkIdType id);
    bool updateKeyPointsInBox(const std::array<double, 3> &first,
                              const std::array<double, 3> &second, bool add);
    bool upsertDisplayedPoint(const visualization::DisplayedPointDefinition &point);
    bool importDisplayedPointsFromCsv(const QString &filePath,
                                      DisplayedPointImportResult *summary = nullptr,
                                      QString *error = nullptr);
    bool setDisplayedPointImuAddress(vtkIdType id, quint8 address);
    bool removeDisplayedPoints(const QVector<vtkIdType> &ids);
    bool displayAllKeyPoints();
    void resetDeformation();
    
    protocol::ProtocolControl &protocol() { return *m_protocol; }
    Calculation::CalculationControl &calculation() { return *m_calculation; }
    visualization::VisualizationControl &visualization() { return *m_visualization; }
    core::MeshGeometryPtr originalGeometry() const { return m_visualization->originalGeometry(); }
    core::DeformationStatisticsPtr ensureResultStatistics(const core::CalculationResultPtr &result) const;

    qint64 modelPolygonCount() const { return m_visualization->modelPolygonCount(); }
    void setfreshFPS(int rate) { m_visualization->setfreshFPS(rate); }
    void setDeformationScale(double scale) { m_visualization->setDeformationScale(scale); }
    bool setScalarColorSettings(const visualization::ScalarColorSettings &s) { return m_visualization->setScalarColorSettings(s); }
    bool setModelColor(const std::array<double, 3> &c) { return m_visualization->setModelColor(c); }
    bool setAxesSettings(const visualization::AxesSettings &s) { return m_visualization->setAxesSettings(s); }
    bool setGridSettings(const visualization::GridSettings &s) { return m_visualization->setGridSettings(s); }
    bool setBackgroundSettings(const visualization::BackgroundSettings &s) { return m_visualization->setBackgroundSettings(s); }
    bool setKeyPoints(const QVector<visualization::KeyPointDefinition> &p) { return m_visualization->setKeyPoints(p); }
    bool setDisplayedPoints(const QVector<visualization::DisplayedPointDefinition> &points);
    bool setKeyPointShape(visualization::KeyPointShape shape) {
        return m_visualization->setKeyPointShape(shape);
    }
    visualization::KeyPointShape keyPointShape() const { return m_visualization->keyPointShape(); }
    bool setKeyPointAxesSettings(const visualization::KeyPointAxesSettings &settings) {
        return m_visualization->setKeyPointAxesSettings(settings);
    }
    visualization::KeyPointAxesSettings keyPointAxesSettings() const {
        return m_visualization->keyPointAxesSettings();
    }
    bool setDisplayedPointOrientation(vtkIdType id, const visualization::KeyPointOrientation &orientation) {
        return m_visualization->setDisplayedPointOrientation(id, orientation);
    }
    bool setDisplayedPointStyle(const visualization::KeyPointStyle &s) { return m_visualization->setDisplayedPointStyle(s); }
    bool setSelectionStyle(const visualization::KeyPointStyle &s) { return m_visualization->setSelectionStyle(s); }
    visualization::KeyPointStyle displayedPointStyle() const { return m_visualization->displayedPointStyle(); }
    visualization::KeyPointStyle selectionStyle() const { return m_visualization->selectionStyle(); }
    
    void setCameraLocked(bool locked) { m_visualization->setCameraLocked(locked); }
    void setCameraPreset(visualization::CameraPreset preset) { m_visualization->setCameraPreset(preset); }
    std::array<double, 3> modelColor() const { return m_visualization->modelColor(); }

    bool displayedPointsVisible() const { return m_visualization->displayedPointsVisible(); }
    
    bool showGrid(visualization::GridPlane plane, bool visible) { return m_visualization->showGrid(plane, visible); }
    void showGrid(bool visible) { m_visualization->showGrid(visible); }
    void showAxes(bool visible) { m_visualization->showAxes(visible); }
    void showDisplayedPoints(bool visible) { m_visualization->showDisplayedPoints(visible); }

    visualization::ScalarColorSettings scalarColorSettings() const { return m_visualization->scalarColorSettings(); }
    visualization::GridSettings gridSettings() const { return m_visualization->gridSettings(); }
    visualization::AxesSettings axesSettings() const { return m_visualization->axesSettings(); }
    visualization::BackgroundSettings backgroundSettings() const { return m_visualization->backgroundSettings(); }
    visualization::CameraSettings cameraSettings() const { return m_visualization->cameraSettings(); }
    visualization::PickedPointInfo selectedPoint() const { return m_visualization->selectedPoint(); }

    QVector<visualization::KeyPointDefinition> keyPoints() const { return m_visualization->keyPoints(); }
    QVector<visualization::DisplayedPointDefinition> displayedPoints() const { return m_visualization->displayedPoints(); }
    QVector<visualization::PickedPointInfo> displayedPointInfos() const { return m_visualization->displayedPointInfos(); }
        
    
  signals:
    void stateChanged();    // 推送状态更新
    void dataChanged();     // 推送数据更新
    void keyPointShapeChanged(fosd::visualization::KeyPointShape shape);
    void keyPointAxesSettingsChanged(const fosd::visualization::KeyPointAxesSettings &settings);
    void displayedPointOrientationsChanged();

    void configurationChanged();
    void configurationApplied(quint64 revision);
    void messageChanged(const QString &message);
    void rawDataReceived(fosd::communication::Channel channel, const QByteArray &bytes,
                         const fosd::communication::Endpoint &peer);
    void sendRequested(fosd::communication::Channel channel, const QByteArray &bytes,
                       const fosd::communication::Endpoint &peer);
    void frameObserved(const fosd::core::FrameSnapshotPtr &frame);
    void frameIgnored(const fosd::core::FrameSnapshotPtr &frame);
    void decoderRejected(const fosd::communication::DecoderError &error);
    void protocolRejected(const fosd::protocol::ProtocolError &error);
    void serialConfigurationChanged(const fosd::communication::SerialConfig &configuration);
    void udpConfigurationChanged(const fosd::communication::UdpConfig &configuration);
    void tcpConfigurationChanged(const fosd::communication::TcpConfig &configuration);
  public slots:
    void notice(const QString &message);
  private slots:
    void frameReceived(const fosd::core::FrameSnapshotPtr &);
    void imuFrameReceived(const fosd::core::FrameSnapshotPtr &);
    void imuMarkerSampleReceived(const fosd::core::ImuQuaternionSample &sample);
    void replayImuSample(const fosd::core::ImuQuaternionSample &sample);
    void imuTransportState(fosd::communication::ConnectionState);
    void hardwareReady(const fosd::core::CalibratedDataPtr &);
    void resultReady(const fosd::core::CalculationResultPtr &);
    void modelLoaded(const fosd::core::MeshGeometryPtr &geometry);
    void modelAccepted(quint64);
    void configurationAccepted(quint64);
    void imuMountingOrderAccepted(quint64 revision, bool changed);
    void transportState(fosd::communication::Channel, fosd::communication::ConnectionState);
    void calculationError(const fosd::Calculation::CalculationError &);
    void storageError(const fosd::storage::StorageError &);
    void storageStarted(const QString &);
    void storageStopped();
    void imuStorageError(const fosd::storage::StorageError &);
    void imuStorageStarted(const QString &);
    void imuStorageStopped();

  private:
    bool startStorage(const QString &, QString *);
    bool startImuStorage(const QString &, QString *);
    void stopDisplayUpdates();
    void clearReconstructionResult();
    bool tryCaptureImuReferenceForModel();
    bool canSolveImu() const;
    void refreshImuMarkerOrientations();
    void syncCalculationExternalPoints();
    bool loadModelInternal(const QString &path, bool autoLoaded);
    bool syncModelForMethod(Calculation::ReconstructionMethod method);
    std::unique_ptr<protocol::ProtocolControl> m_protocol;
    std::unique_ptr<Calculation::CalculationControl> m_calculation;
    std::unique_ptr<replay::ReplayControl> m_replay;
    std::unique_ptr<visualization::VisualizationControl> m_visualization;
    Calculation::CalculationConfiguration m_configuration, m_pendingConfiguration;
    core::FrameSnapshotPtr m_frame;
    core::FrameSnapshotPtr m_imuFrame, m_pendingImuFrame;
    core::ExternalPointMap m_syncedExternalPoints;
    struct FrameReduction {
        std::weak_ptr<const core::CalculationResult> frame;
        core::DeformationStatisticsPtr statistics;
    };
    mutable QVector<FrameReduction> m_frameReductions;
    QHash<quint8, visualization::KeyPointOrientation> m_imuMarkerOrientations;
    void loadYzxProfile();
    std::shared_ptr<const Calculation::YzxFiveIFE> m_yzx;
    Calculation::Strain m_yzxZero, m_yzxFileZero;
    QTimer m_imuMarkerTimer;
    core::CalibratedDataPtr m_hardware;
    core::CalculationResultPtr m_result;
    config::ParameterStore m_parameters;
    int m_baselineCount = 0, m_baselineTarget = 20, m_baselineTimeout = 10000;
    QVector<double> m_baselineSum;
    QString m_baselineIdentity, m_activeIdentity, m_pendingIdentity, m_lastNotice;
    QString m_recordingPath, m_recordingError;
    quint64 m_recordingRows = 0;
    qint64 m_recordingBytes = -1;
    QString m_imuRecordingPath, m_imuRecordingError;
    quint64 m_imuRecordingRows = 0;
    qint64 m_imuRecordingBytes = -1;
    QString m_loadedModelPath;
    QElapsedTimer m_baselineClock;
    QTimer m_baselineTimer;
    quint64 m_baselineRevision = 0, m_runStartFrameRevision = 0, m_modelRevision = 0,
            m_configurationRevision = 0, m_modelGeneration = 0;
    bool m_solving = false, m_running = false, m_displayPaused = false, m_recording = false,
         m_storagePending = false, m_imuRecording = false, m_imuStoragePending = false,
         m_modelPending = false, m_configurationPending = false;
    bool m_fbgConfigured = false, m_fbgSolving = false, m_imuConnected = false,
         m_imuReferenceReady = false, m_imuReferencePending = false, m_imuModelSupported = false;
    bool m_imuMembraneModelSupported = false, m_captureImuOnModelLoad = false;
    bool m_modelAutoLoaded = false, m_inManagedModelLoad = false;
    Calculation::ReconstructionMethod m_method = Calculation::ReconstructionMethod::ModelPreview;
    StoragePreferences m_storagePreferences;
    ImuStoragePreferences m_imuStoragePreferences;
    QQueue<quint64> m_modelRequests;
    communication::ConnectionState m_states[3] = {communication::ConnectionState::Closed,
                                                  communication::ConnectionState::Closed,
                                                  communication::ConnectionState::Closed};
};
} // namespace application
} // namespace fosd
