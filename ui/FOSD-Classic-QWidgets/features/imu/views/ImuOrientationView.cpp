#include "ImuOrientationView.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QTimer>
#include <QVTKOpenGLNativeWidget.h>
#include <vtkActor.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCubeSource.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkMatrix4x4.h>
#include <vtkNamedColors.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include <cmath>
#include <memory>

namespace fosd {
namespace ui {
namespace classic {
namespace {

class ImuVtkWidget final : public QVTKOpenGLNativeWidget {
public:
    explicit ImuVtkWidget(QWidget *parent = nullptr) : QVTKOpenGLNativeWidget(parent) {}

protected:
    void wheelEvent(QWheelEvent *event) override {
        QVTKOpenGLNativeWidget::wheelEvent(event);
        event->accept();
    }
};

vtkSmartPointer<vtkMatrix4x4> quaternionMatrix(const std::array<double, 4> &quaternion) {
    double w = quaternion[0];
    double x = quaternion[1];
    double y = quaternion[2];
    double z = quaternion[3];
    const double norm = std::sqrt(w * w + x * x + y * y + z * z);
    if (norm > 1e-12) {
        w /= norm;
        x /= norm;
        y /= norm;
        z /= norm;
    } else {
        w = 1.0;
        x = y = z = 0.0;
    }

    auto matrix = vtkSmartPointer<vtkMatrix4x4>::New();
    matrix->Identity();
    matrix->SetElement(0, 0, 1.0 - 2.0 * (y * y + z * z));
    matrix->SetElement(0, 1, 2.0 * (x * y - z * w));
    matrix->SetElement(0, 2, 2.0 * (x * z + y * w));
    matrix->SetElement(1, 0, 2.0 * (x * y + z * w));
    matrix->SetElement(1, 1, 1.0 - 2.0 * (x * x + z * z));
    matrix->SetElement(1, 2, 2.0 * (y * z - x * w));
    matrix->SetElement(2, 0, 2.0 * (x * z - y * w));
    matrix->SetElement(2, 1, 2.0 * (y * z + x * w));
    matrix->SetElement(2, 2, 1.0 - 2.0 * (x * x + y * y));
    return matrix;
}
}

struct ImuOrientationView::RenderState {
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkActor> cube;
    vtkSmartPointer<vtkAxesActor> axes;
    vtkSmartPointer<vtkTextActor> label;
};

ImuOrientationView::ImuOrientationView(QWidget *parent)
    : QWidget(parent), m_vtk(new ImuVtkWidget(this)),
      m_refreshTimer(new QTimer(this)), m_render(new RenderState) {
    setObjectName(QStringLiteral("imuOrientationView"));
    setMinimumHeight(220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(6, 2, 4, 2);
    auto *title = new QLabel(tr("IMU 姿态"), this);
    title->setStyleSheet(QStringLiteral("font-weight: 600;"));
    toolbar->addWidget(title);
    toolbar->addStretch(1);
    m_closeButton = new QPushButton(QStringLiteral("×"), this);
    m_closeButton->setObjectName(QStringLiteral("pbtn_ImuOrientationClose"));
    m_closeButton->setToolTip(tr("关闭此 IMU 视图"));
    m_closeButton->setFixedSize(24, 24);
    m_closeButton->setCursor(Qt::PointingHandCursor);
    toolbar->addWidget(m_closeButton);
    layout->addLayout(toolbar);
    layout->addWidget(m_vtk, 1);

    m_vtk->setFocusPolicy(Qt::StrongFocus);
    m_vtk->setAttribute(Qt::WA_NoMousePropagation, true);
    connect(m_closeButton, &QPushButton::clicked, this,
            [this] { emit closeRequested(m_deviceAddress); });

    auto window = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
    m_vtk->SetRenderWindow(window);
    m_render->renderer = vtkSmartPointer<vtkRenderer>::New();
    m_render->renderer->SetBackground(0.07, 0.10, 0.15);
    window->AddRenderer(m_render->renderer);

    const auto colors = vtkSmartPointer<vtkNamedColors>::New();
    auto cube = vtkSmartPointer<vtkCubeSource>::New();
    cube->SetXLength(48.0);
    cube->SetYLength(48.0);
    cube->SetZLength(48.0);
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputConnection(cube->GetOutputPort());
    m_render->cube = vtkSmartPointer<vtkActor>::New();
    m_render->cube->SetMapper(mapper);
    m_render->cube->GetProperty()->SetColor(0.20, 0.62, 0.92);
    m_render->cube->GetProperty()->SetEdgeColor(colors->GetColor3d("White").GetData());
    m_render->cube->GetProperty()->EdgeVisibilityOn();
    m_render->renderer->AddActor(m_render->cube);

    m_render->axes = vtkSmartPointer<vtkAxesActor>::New();
    m_render->axes->SetTotalLength(78.0, 78.0, 78.0);
    m_render->axes->SetShaftTypeToCylinder();
    m_render->renderer->AddActor(m_render->axes);

    m_render->label = vtkSmartPointer<vtkTextActor>::New();
    m_render->label->SetInput("IMU 0x50");
    m_render->label->SetPosition(16, 16);
    m_render->label->GetTextProperty()->SetColor(1.0, 1.0, 1.0);
    m_render->label->GetTextProperty()->SetFontSize(22);
    m_render->renderer->AddActor2D(m_render->label);

    connect(m_refreshTimer, &QTimer::timeout, this, &ImuOrientationView::updateActors);
    m_refreshTimer->setInterval(33);
    m_refreshTimer->start();
    resetView();
}

ImuOrientationView::~ImuOrientationView() = default;

void ImuOrientationView::setDeviceAddress(quint8 address) {
    if (address < core::ImuFirstAddress || address > core::ImuLastAddress)
        return;
    m_deviceAddress = address;
    const QByteArray text = QStringLiteral("IMU 0x%1")
                                .arg(address, 2, 16, QLatin1Char('0')).toUtf8();
    m_render->label->SetInput(text.constData());
    m_dirty = true;
    updateActors();
}

void ImuOrientationView::updatePose(quint8 address,
                                    const std::array<double, 4> &quaternionWxyz) {
    if (address != m_deviceAddress)
        return;
    m_quaternion = quaternionWxyz;
    m_valid = true;
    m_dirty = true;
}

void ImuOrientationView::setMountingOrder(const MountingOrder &) {
}

void ImuOrientationView::setSensorVisible(quint8 address, bool visible) {
    if (address != m_deviceAddress)
        return;
    m_visible = visible;
    m_dirty = true;
    updateActors();
}

void ImuOrientationView::resetView() {
    m_render->renderer->ResetCamera();
    auto *camera = m_render->renderer->GetActiveCamera();
    camera->SetPosition(260.0, -420.0, 280.0);
    camera->SetFocalPoint(0.0, 0.0, 0.0);
    camera->SetViewUp(0.0, 0.0, 1.0);
    m_render->renderer->ResetCameraClippingRange();
    m_vtk->GetRenderWindow()->Render();
}

void ImuOrientationView::updateActors() {
    if (!m_dirty)
        return;
    m_render->cube->SetVisibility(m_visible);
    m_render->axes->SetVisibility(m_visible);
    m_render->label->SetVisibility(m_visible);
    if (m_visible && m_valid) {
        auto matrix = quaternionMatrix(m_quaternion);
        m_render->cube->SetUserMatrix(matrix);
        m_render->axes->SetUserMatrix(matrix);
    }
    m_vtk->GetRenderWindow()->Render();
    m_dirty = false;
}

} // namespace classic
} // namespace ui
} // namespace fosd
