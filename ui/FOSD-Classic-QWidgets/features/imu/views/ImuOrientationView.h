#pragma once

#include "core/Datamodel/ImuFrame.h"
#include <QWidget>
#include <array>

class QTimer;
class QPushButton;
class QVTKOpenGLNativeWidget;

namespace fosd {
namespace ui {
namespace classic {

class ImuOrientationView final : public QWidget {
    Q_OBJECT
public:
    using MountingOrder = std::array<int, core::ImuCount>;

    explicit ImuOrientationView(QWidget *parent = nullptr);
    ~ImuOrientationView() override;

    void setDeviceAddress(quint8 address);
    quint8 deviceAddress() const { return m_deviceAddress; }
    void updatePose(quint8 address, const std::array<double, 4> &quaternionWxyz);
    void setMountingOrder(const MountingOrder &order);
    void setSensorVisible(quint8 address, bool visible);
    void resetView();

signals:
    void closeRequested(quint8 address);

private:
    void updateActors();

    QVTKOpenGLNativeWidget *m_vtk = nullptr;
    QTimer *m_refreshTimer = nullptr;
    QPushButton *m_closeButton = nullptr;
    quint8 m_deviceAddress = core::ImuFirstAddress;
    std::array<double, 4> m_quaternion{{1.0, 0.0, 0.0, 0.0}};
    bool m_valid = false;
    bool m_visible = true;
    struct RenderState;
    std::unique_ptr<RenderState> m_render;
    bool m_dirty = true;
};

} // namespace classic
} // namespace ui
} // namespace fosd
