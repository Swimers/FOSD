#include "KeyPointCreator.h"
#include <vtkActor.h>
#include <vtkArrowSource.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkCubeSource.h>
#include <vtkSphereSource.h>
#include <vtkPolyDataMapper.h>
#include <vtkPropAssembly.h>
#include <vtkProperty.h>
#include <vtkTextProperty.h>
#include <algorithm>
#include <cmath>
namespace fosd {
namespace visualization {
namespace {
constexpr double RadiansPerDegree = 0.017453292519943295;

bool normalizeQuaternion(std::array<double, 4> &q) {
    double scale = 0.0;
    for (double component : q) {
        if (!std::isfinite(component))
            return false;
        scale = std::max(scale, std::abs(component));
    }
    if (scale == 0.0)
        return false;
    double normSquared = 0.0;
    for (double &component : q) {
        component /= scale;
        normSquared += component * component;
    }
    const double norm = std::sqrt(normSquared);
    for (double &component : q)
        component /= norm;
    return true;
}

std::array<double, 4> multiply(const std::array<double, 4> &a, const std::array<double, 4> &b) {
    return {{a[0]*b[0] - a[1]*b[1] - a[2]*b[2] - a[3]*b[3],
             a[0]*b[1] + a[1]*b[0] + a[2]*b[3] - a[3]*b[2],
             a[0]*b[2] - a[1]*b[3] + a[2]*b[0] + a[3]*b[1],
             a[0]*b[3] + a[1]*b[2] - a[2]*b[1] + a[3]*b[0]}};
}

void createAxes(KeyPointActors &actors) {
    actors.axes = vtkSmartPointer<vtkPropAssembly>::New();
    actors.axes->PickableOff();
    actors.axes->UseBoundsOff();
    auto source = vtkSmartPointer<vtkArrowSource>::New();
    source->SetTipLength(0.2);
    source->SetTipRadius(0.055);
    source->SetShaftRadius(0.018);
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputConnection(source->GetOutputPort());
    mapper->ScalarVisibilityOff();
    const char *const names[3] = {"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        auto &arrow = actors.axisArrows[axis];
        arrow = vtkSmartPointer<vtkActor>::New();
        arrow->SetMapper(mapper);
        arrow->PickableOff();
        arrow->UseBoundsOff();
        arrow->GetProperty()->SetColor(axis == 0, axis == 1, axis == 2);
        arrow->GetProperty()->LightingOff();
        actors.axes->AddPart(arrow);

        auto &label = actors.axisLabels[axis];
        label = vtkSmartPointer<vtkBillboardTextActor3D>::New();
        label->SetInput(names[axis]);
        label->PickableOff();
        label->UseBoundsOff();
        label->GetTextProperty()->SetColor(axis == 0, axis == 1, axis == 2);
        actors.axes->AddPart(label);
    }
}

void updateAxesPositions(KeyPointActors &actors) {
    if (actors.shape != KeyPointShape::Cube || !actors.axes)
        return;
    const auto *center = actors.marker->GetPosition();
    const double length = 1.25 * actors.cubeSource->GetXLength();
    for (int axis = 0; axis < 3; ++axis) {
        auto &arrow = actors.axisArrows[axis];
        const auto &d = actors.axisDirections[axis];
        arrow->SetPosition(center[0], center[1], center[2]);
        arrow->SetScale(length);
        actors.axisLabels[axis]->SetPosition(center[0] + length * 1.08 * d[0],
                                            center[1] + length * 1.08 * d[1],
                                            center[2] + length * 1.08 * d[2]);
    }
}

void updateLabel(KeyPointActors &actors) {
    const auto *position = actors.marker->GetPosition();
    const auto id = QString::number(qlonglong(actors.pointId));
    const auto title = actors.shape == KeyPointShape::Cube && actors.text != id
                           ? QStringLiteral("%1 (ID %2)").arg(actors.text, id) : actors.text;
    const auto text = QStringLiteral("%1\nX: %2  Y: %3  Z: %4 mm")
                          .arg(title)
                          .arg(position[0], 0, 'f', 2)
                          .arg(position[1], 0, 'f', 2)
                          .arg(position[2], 0, 'f', 2);
    actors.label->SetInput((text + actors.poseText).toUtf8().constData());
}
} // namespace

KeyPointOrientation KeyPointOrientation::fromEulerDegrees(const std::array<double, 3> &xyz) {
    KeyPointOrientation orientation;
    if (!std::all_of(xyz.begin(), xyz.end(), [](double angle) { return std::isfinite(angle); })) {
        orientation.quaternionWxyz = {{0.0, 0.0, 0.0, 0.0}};
        return orientation;
    }
    const double x = std::remainder(xyz[0], 360.0) * RadiansPerDegree / 2.0;
    const double y = std::remainder(xyz[1], 360.0) * RadiansPerDegree / 2.0;
    const double z = std::remainder(xyz[2], 360.0) * RadiansPerDegree / 2.0;
    const double cx = std::cos(x), cy = std::cos(y), cz = std::cos(z);
    const double sx = std::sin(x), sy = std::sin(y), sz = std::sin(z);
    orientation.quaternionWxyz = {{cx * cy * cz + sx * sy * sz, sx * cy * cz - cx * sy * sz,
                                  cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz}};
    return orientation;
}

std::array<double, 3> KeyPointOrientation::toEulerDegrees() const {
    auto q = quaternionWxyz;
    if (!normalizeQuaternion(q))
        return {};
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    const double sinPitch = 2.0 * (w*y - z*x);
    // At gimbal lock choose roll = 0 and place the remaining rotation in yaw.
    if (std::abs(sinPitch) >= 1.0 - 1e-12)
        return {{0.0, std::copysign(90.0, sinPitch),
                 std::remainder(2.0 * std::atan2(z, w) / RadiansPerDegree, 360.0)}};
    return {{std::atan2(2.0 * (w*x + y*z), 1.0 - 2.0 * (x*x + y*y)) / RadiansPerDegree,
             std::asin(sinPitch) / RadiansPerDegree,
             std::atan2(2.0 * (w*z + x*y), 1.0 - 2.0 * (y*y + z*z)) / RadiansPerDegree}};
}

bool KeyPointOrientation::isValid() const {
    auto q = quaternionWxyz;
    return normalizeQuaternion(q);
}

bool KeyPointCreator::validateStyle(const KeyPointStyle &style, QString *error) {
    if (error)
        error->clear();
    bool valid = std::isfinite(style.radiusMm) && style.radiusMm > 0 && style.fontSize >= 1 &&
                 style.fontSize <= 256 && style.sphereResolution >= 4 &&
                 style.sphereResolution <= 128;
    for (int axis = 0; axis < 3; ++axis)
        valid = valid && std::isfinite(style.labelOffsetMm[axis]) &&
                std::isfinite(style.color[axis]) && style.color[axis] >= 0 &&
                style.color[axis] <= 1 && std::isfinite(style.labelColor[axis]) &&
                style.labelColor[axis] >= 0 && style.labelColor[axis] <= 1;
    if (!valid && error)
        *error =
            QStringLiteral("Invalid key point radius, RGB, label offset, font size or resolution");
    return valid;
}

KeyPointActors KeyPointCreator::create(vtkIdType id, const std::array<double, 3> &position,
                                       const QString &label, const KeyPointStyle &style,
                                       KeyPointShape shape, double cubeSideLengthMm) {
    KeyPointActors actors;
    if (id < 0 || !validateStyle(style))
        return actors;
    for (double value : position)
        if (!std::isfinite(value))
            return actors;

    actors.pointId = id;
    actors.text = label.isEmpty() ? QString::number(qlonglong(id)) : label;
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->ScalarVisibilityOff();
    actors.marker = vtkSmartPointer<vtkActor>::New();
    actors.marker->SetMapper(mapper);
    actors.marker->PickableOff();
    actors.marker->UseBoundsOff();

    actors.label = vtkSmartPointer<vtkBillboardTextActor3D>::New();
    actors.label->PickableOff();
    actors.label->UseBoundsOff();

    configure(actors, style, shape, cubeSideLengthMm);
    setOrientation(actors, shape, {});
    setPosition(actors, position, style);

    return actors;
}

void KeyPointCreator::configure(KeyPointActors &actors, const KeyPointStyle &style,
                                KeyPointShape shape, double cubeSideLengthMm) {
    if (!actors.marker || !actors.label || !validateStyle(style))
        return;
    actors.shape = shape;
    auto *mapper = actors.marker->GetMapper();
    if (shape == KeyPointShape::Cube) {
        if (!actors.cubeSource)
            actors.cubeSource = vtkSmartPointer<vtkCubeSource>::New();
        const double side = cubeSideLengthMm > 0.0 ? cubeSideLengthMm : 2.0 * style.radiusMm;
        actors.cubeSource->SetXLength(side);
        actors.cubeSource->SetYLength(side);
        actors.cubeSource->SetZLength(side);
        mapper->SetInputConnection(actors.cubeSource->GetOutputPort());
        if (!actors.axes)
            createAxes(actors);
        for (const auto &label : actors.axisLabels)
            label->GetTextProperty()->SetFontSize(style.fontSize);
    } else {
        if (!actors.sphereSource)
            actors.sphereSource = vtkSmartPointer<vtkSphereSource>::New();
        actors.sphereSource->SetRadius(style.radiusMm);
        actors.sphereSource->SetThetaResolution(style.sphereResolution);
        actors.sphereSource->SetPhiResolution(style.sphereResolution);
        mapper->SetInputConnection(actors.sphereSource->GetOutputPort());
    }
    actors.marker->GetProperty()->SetColor(style.color[0], style.color[1], style.color[2]);
    actors.label->GetTextProperty()->SetColor(style.labelColor[0], style.labelColor[1],
                                              style.labelColor[2]);
    actors.label->GetTextProperty()->SetFontSize(style.fontSize);
    actors.label->SetVisibility(style.labelsVisible);
}

void KeyPointCreator::setOrientation(KeyPointActors &actors, KeyPointShape shape,
                                     const KeyPointOrientation &orientation,
                                     const KeyPointAxesSettings &axesSettings) {
    if (!actors.marker)
        return;
    auto q = orientation.quaternionWxyz;
    if (!normalizeQuaternion(q))
        return;
    actors.orientation.quaternionWxyz = q;
    actors.marker->SetOrientation(0.0, 0.0, 0.0);
    if (shape != KeyPointShape::Cube) {
        actors.poseText.clear();
        updateLabel(actors);
        return;
    }
    if (q[0] < 0.0)
        for (double &component : q)
            component = -component;
    const double sinHalfAngle = std::hypot(std::hypot(q[1], q[2]), q[3]);
    if (sinHalfAngle > 0.0) {
        const double angle = 2.0 * std::atan2(sinHalfAngle, q[0]) / RadiansPerDegree;
        actors.marker->RotateWXYZ(angle, q[1] / sinHalfAngle, q[2] / sinHalfAngle,
                                 q[3] / sinHalfAngle);
    }
    const auto angles = actors.orientation.toEulerDegrees();
    actors.poseText = QStringLiteral("\nRoll: %1  Pitch: %2  Yaw: %3 deg")
                          .arg(angles[0], 0, 'f', 1).arg(angles[1], 0, 'f', 1).arg(angles[2], 0, 'f', 1);
    updateLabel(actors);
    configureAxes(actors, axesSettings);
}

void KeyPointCreator::configureAxes(KeyPointActors &actors, const KeyPointAxesSettings &settings) {
    if (actors.shape != KeyPointShape::Cube || !actors.axes)
        return;
    const auto offset = KeyPointOrientation::fromEulerDegrees(settings.initialEulerDegrees);
    auto q = multiply(actors.orientation.quaternionWxyz, offset.quaternionWxyz);
    if (!normalizeQuaternion(q))
        return;
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    actors.axisDirections = {{{{1 - 2*(y*y + z*z), 2*(x*y + w*z), 2*(x*z - w*y)}},
                             {{2*(x*y - w*z), 1 - 2*(x*x + z*z), 2*(y*z + w*x)}},
                             {{2*(x*z + w*y), 2*(y*z - w*x), 1 - 2*(x*x + y*y)}}}};
    for (int axis = 0; axis < 3; ++axis) {
        auto &arrow = actors.axisArrows[axis];
        const auto &d = actors.axisDirections[axis];
        const double transverse = std::hypot(d[1], d[2]);
        arrow->SetOrientation(0.0, 0.0, 0.0);
        if (transverse > 1e-12)
            arrow->RotateWXYZ(std::atan2(transverse, d[0]) / RadiansPerDegree,
                              0.0, -d[2] / transverse, d[1] / transverse);
        else if (d[0] < 0.0)
            arrow->RotateZ(180.0);
        arrow->SetVisibility(settings.visible[axis]);
        actors.axisLabels[axis]->SetVisibility(settings.visible[axis]);
    }
    updateAxesPositions(actors);
}

void KeyPointCreator::setPosition(KeyPointActors &actors, const std::array<double, 3> &position,
                                  const KeyPointStyle &style) {
    if (!actors.marker || !actors.label)
        return;
    actors.marker->SetPosition(position[0], position[1], position[2]);
    actors.label->SetPosition(position[0] + style.labelOffsetMm[0],
                              position[1] + style.labelOffsetMm[1],
                              position[2] + style.labelOffsetMm[2]);
    updateLabel(actors);
    updateAxesPositions(actors);
}
} // namespace visualization
} // namespace fosd
