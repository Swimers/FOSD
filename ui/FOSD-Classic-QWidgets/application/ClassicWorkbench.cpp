#include "FOSD-Classic-QWidgets/application/ClassicWorkbench.h"
#include "FOSD-Classic-QWidgets/model/WorkbenchModel.h"
#include "FOSD-Classic-QWidgets/application/WorkbenchPresenter.h"
#include "FOSD-Classic-QWidgets/controls/renderhostwidget.h"
#include "FOSD-Classic-QWidgets/features/imu/views/ImuAcquisitionView.h"
#include <QVTKOpenGLNativeWidget.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <QOpenGLContext>
#include <QSurfaceFormat>
#include <QTimer>
#include <QComboBox>
#include <QEvent>
#include <utility>
#include "ui_WorkbenchRenderSurface.h"

namespace {
QSurfaceFormat preferredVtkSurfaceFormat() {
    static const QSurfaceFormat cached = []() {
        const auto base = QVTKOpenGLNativeWidget::defaultFormat();
        for (const auto &ver : {std::pair<int, int>{4, 3}, std::pair<int, int>{3, 3}}) {
            QSurfaceFormat candidate = base;
            candidate.setVersion(ver.first, ver.second);
            candidate.setProfile(QSurfaceFormat::CoreProfile);
            QOpenGLContext ctx;
            ctx.setFormat(candidate);
            if (ctx.create()) {
                const auto actual = ctx.format();
                if (actual.majorVersion() > ver.first ||
                    (actual.majorVersion() == ver.first && actual.minorVersion() >= ver.second)) {
                    return candidate;
                }
            }
        }
        return base;
    }();
    return cached;
}
// VTK 9.7's QVTKOpenGLNativeWidget::event() forwards events to
// QVTKRenderWindowAdapter without checking isEnabled(), so guard against
// direct sendEvent/postEvent calls while the viewport is disabled.
class DisabledVtkInputFilter final : public QObject {
  public:
    using QObject::QObject;

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && !widget->isEnabled()) {
            switch (event->type()) {
                case QEvent::MouseButtonPress:
                case QEvent::MouseButtonRelease:
                case QEvent::MouseButtonDblClick:
                case QEvent::MouseMove:
                case QEvent::HoverEnter:
                case QEvent::HoverMove:
                case QEvent::HoverLeave:
                case QEvent::Wheel:
                case QEvent::KeyPress:
                case QEvent::KeyRelease:
                case QEvent::TouchBegin:
                case QEvent::TouchUpdate:
                case QEvent::TouchEnd:
                    return true;
                default:
                    break;
            }
        }
        return QObject::eventFilter(watched, event);
    }
};
} // namespace

ClassicWorkbench::ClassicWorkbench(QWidget *parent)
    : fosd::ui::classic::WorkbenchView(parent),
      m_renderWindow(vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New()),
      m_model(new fosd::application::WorkbenchModel),
      m_presenter(new fosd::ui::classic::WorkbenchPresenter(this, m_model.get(), this)) {
        
    auto *surface = new QWidget(renderHost());
    Ui::WorkbenchRenderSurface renderUi;
    renderUi.setupUi(surface);
    renderUi.workbenchVtkSurface->setFormat(preferredVtkSurfaceFormat());
    renderUi.workbenchVtkSurface->setRenderWindow(m_renderWindow);
    renderUi.workbenchVtkSurface->installEventFilter(
        new DisabledVtkInputFilter(renderUi.workbenchVtkSurface));
    renderHost()->setSurface(surface);
    m_model->attach(m_renderWindow);

    using fosd::communication::ConnectionState;
    using fosd::protocol::ProtocolControl;
    using fosd::ui::classic::ImuAcquisitionView;
    using fosd::application::RecordingState;
    using fosd::application::WorkbenchModel;
    using fosd::Calculation::CalculationControl;
    using fosd::Calculation::CalculationError;
    using fosd::Calculation::ImuMountingOrder;
    auto *imu = imuAcquisitionView();
    auto *protocol = &m_model->protocol();
    auto *calculation = &m_model->calculation();
    connect(imu, &ImuAcquisitionView::startRequested, protocol,
            [protocol](const QString &port, int baud) { protocol->startImuAcquisition(port, baud); });
    connect(imu, &ImuAcquisitionView::stopRequested, protocol, &ProtocolControl::stopImuAcquisition);
    connect(imu, &ImuAcquisitionView::scanRequested, protocol,
            [protocol, imu](bool fullScan) {
                auto *port = imu->findChild<QComboBox *>(QStringLiteral("combo_ImuPort"));
                protocol->scanImuDevices(fullScan ? QString() : (port ? port->currentData().toString() : QString()),
                                        fullScan);
            });
    connect(protocol, &ProtocolControl::imuScanFinished, imu, &ImuAcquisitionView::showScanResult);
    connect(protocol, &ProtocolControl::imuScanError, imu, &ImuAcquisitionView::showScanError);
    connect(imu, &ImuAcquisitionView::addressChangeRequested, protocol,
            &ProtocolControl::changeImuAddress);
    connect(protocol, &ProtocolControl::imuAddressChanged, imu,
            [imu](quint8 oldAddress, quint8 newAddress) {
                imu->showAddressChangeResult(true,
                    QObject::tr("0x%1 → 0x%2").arg(oldAddress, 2, 16, QLatin1Char('0'))
                                             .arg(newAddress, 2, 16, QLatin1Char('0')));
            });
    connect(protocol, &ProtocolControl::imuAddressChangeError, imu,
            [imu](const QString &message) { imu->showAddressChangeResult(false, message); });
    connect(protocol, &ProtocolControl::imuStateChanged, imu, [imu](ConnectionState state) {
        imu->setPortOpen(state == ConnectionState::Connected);
    });
    connect(protocol, &ProtocolControl::imuSampleReady, imu,
            [imu](const fosd::core::ImuQuaternionSample &sample) {
                imu->showSample(sample.address, sample.quaternionWxyz, sample.receivedAtUtc);
            });
    connect(protocol, &ProtocolControl::imuErrorOccurred, imu,
            [imu](const fosd::protocol::ProtocolError &error) {
                imu->showError(error.imuAddress, error.message);
            });
    const auto toViewFilter = [](const fosd::protocol::ImuFilterSettings &s) {
        ImuAcquisitionView::FilterSettings view;
        view.movingAverageEnabled = s.movingAverageEnabled;
        view.movingAverageWindow = s.movingAverageWindow;
        view.lowPassEnabled = s.lowPassEnabled;
        view.lowPassAlpha = s.lowPassAlpha;
        return view;
    };
    imu->setFilterSettings(toViewFilter(protocol->imuFilterSettings()));
    connect(imu, &ImuAcquisitionView::filterSettingsRequested, protocol,
            [protocol](const ImuAcquisitionView::FilterSettings &view) {
                fosd::protocol::ImuFilterSettings settings;
                settings.movingAverageEnabled = view.movingAverageEnabled;
                settings.movingAverageWindow = view.movingAverageWindow;
                settings.lowPassEnabled = view.lowPassEnabled;
                settings.lowPassAlpha = view.lowPassAlpha;
                protocol->setImuFilterSettings(settings);
            });
    connect(protocol, &ProtocolControl::imuFilterSettingsAvailable, imu,
            [imu, toViewFilter](const fosd::protocol::ImuFilterSettings &settings) {
                imu->setFilterSettings(toViewFilter(settings));
            });
    connect(protocol, &ProtocolControl::imuFilterSettingsAccepted, imu,
            &ImuAcquisitionView::filterSettingsAccepted);
    connect(protocol, &ProtocolControl::imuFilterSettingsError, imu,
            &ImuAcquisitionView::showFilterSettingsError);
    connect(imu, &ImuAcquisitionView::mountingOrdersRequested, calculation,
            [calculation](const ImuAcquisitionView::MountingOrder &bsplineOrder,
                          const ImuAcquisitionView::MountingOrder &membraneOrder) {
                ImuMountingOrder order;
                order.sensorAddresses = bsplineOrder;
                order.membraneSensorAddresses = membraneOrder;
                calculation->setImuMountingOrder(order);
            });
    connect(calculation, &CalculationControl::imuMountingOrderAvailable, imu,
            [imu](const ImuMountingOrder &order) {
                imu->setMountingOrders(order.sensorAddresses, order.membraneSensorAddresses);
            });
    connect(m_model.get(), &WorkbenchModel::stateChanged, imu, [this, imu] {
        const auto method = m_model->state().reconstructionMethod;
        if (fosd::Calculation::isImuMethod(method))
            imu->setActiveMountingScheme(
                static_cast<int>(fosd::Calculation::imuSchemeForMethod(method)));
    });
    connect(calculation, &CalculationControl::imuMountingOrderAccepted, imu,
            [imu](quint64, bool changed) { imu->mountingOrderAccepted(changed); });
    connect(calculation, &CalculationControl::errorOccurred, imu, [imu](const CalculationError &error) {
        if (error.operation == QStringLiteral("imuMountingOrder"))
            imu->showMountingOrderError(error.message);
    });
    const auto initialImuPrefs = m_model->imuStoragePreferences();
    imu->setRecordingOptions(initialImuPrefs.format, initialImuPrefs.fields);
    connect(imu, &ImuAcquisitionView::recordingOptionsChanged, this,
            [this, imu](fosd::storage::StorageFormat format, fosd::storage::ImuFields fields) {
                auto prefs = m_model->imuStoragePreferences();
                prefs.format = format;
                prefs.fields = fields;
                QString error;
                if (!m_model->setImuStoragePreferences(prefs, &error)) {
                    imu->showRecordingError(error);
                    m_model->notice(error);
                }
            });
    const auto updateImuRecording = [this, imu] {
        const auto state = m_model->state();
        const bool recording = state.imuRecording == RecordingState::Recording ||
                               state.imuRecording == RecordingState::Stopping;
        const bool pending = state.imuRecording == RecordingState::Starting ||
                             state.imuRecording == RecordingState::Stopping;
        imu->setRecordingState(recording, pending, state.imuRecordingPath, state.imuRecordingError,
                               state.replaying);
    };
    connect(m_model.get(), &WorkbenchModel::stateChanged, imu, updateImuRecording);
    updateImuRecording();
    connect(imu, &ImuAcquisitionView::recordingRequested, this, [this, imu](bool enabled) {
        QString path;
        if (enabled) {
            path = chooseFile(true, tr("选择 IMU 存储文件"), tr("CSV (*.csv);;SQLite (*.sqlite *.db)"));
            if (path.isEmpty())
                return;
        }
        QString error;
        if (!m_model->setImuRecording(enabled, path, &error)) {
            imu->showRecordingError(error);
            m_model->notice(error);
        }
    });
    QTimer::singleShot(0, m_presenter.get(), &fosd::ui::classic::WorkbenchPresenter::initialize);
}

ClassicWorkbench::~ClassicWorkbench() {
    m_model->visualization().detach();
}
