#include "FOSD-Classic-QWidgets/application/ClassicWorkbench.h"
#include "FOSD-Classic-QWidgets/model/WorkbenchModel.h"
#include "FOSD-Classic-QWidgets/application/WorkbenchPresenter.h"
#include "FOSD-Classic-QWidgets/controls/renderhostwidget.h"
#include "FOSD-Classic-QWidgets/features/imu/views/ImuAcquisitionView.h"
#include <QVTKOpenGLNativeWidget.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <QTimer>
#include "ui_WorkbenchRenderSurface.h"

ClassicWorkbench::ClassicWorkbench(QWidget *parent)
    : fosd::ui::classic::WorkbenchView(parent),
      m_renderWindow(vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New()),
      m_model(new fosd::application::WorkbenchModel),
      m_presenter(new fosd::ui::classic::WorkbenchPresenter(this, m_model.get(), this)) {
        
    auto *surface = new QWidget(renderHost());
    Ui::WorkbenchRenderSurface renderUi;
    renderUi.setupUi(surface);
    renderUi.workbenchVtkSurface->SetRenderWindow(m_renderWindow);
    renderHost()->setSurface(surface);
    m_model->attach(m_renderWindow);

    using fosd::communication::ConnectionState;
    using fosd::protocol::ProtocolControl;
    using fosd::ui::classic::ImuAcquisitionView;
    auto *imu = imuAcquisitionView();
    auto *protocol = &m_model->protocol();
    connect(imu, &ImuAcquisitionView::startRequested, protocol,
            [protocol](const QString &port, int baud) { protocol->startImuAcquisition(port, baud); });
    connect(imu, &ImuAcquisitionView::stopRequested, protocol, &ProtocolControl::stopImuAcquisition);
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
    QTimer::singleShot(0, m_presenter.get(), &fosd::ui::classic::WorkbenchPresenter::initialize);
}

ClassicWorkbench::~ClassicWorkbench() {
    m_model->visualization().detach();
}
