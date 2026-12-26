#pragma once
#include "config/interfaces/CoreParameters.h"
#include "core/models/ModelData.h"
#include <QMetaType>
#include <QString>
#include <array>

#include <vtkSmartPointer.h>
#include <vtkType.h>

class vtkActor;
class vtkBillboardTextActor3D;
class vtkCubeSource;
class vtkPropAssembly;
class vtkSphereSource;

namespace fosd {

namespace visualization {

// 颜色映射相关
struct PointScalarField {               // 通用点标量场：与硬件应变数组解耦，任何逐点物理量都可经此结构送入着色。键必须与模型的 VTK 点 ID 一致；自定义场须显式绑定模型版本，版本不符则拒绝应用。
    QString id;                         // 场标识，用于判空与区分不同数据源
    QString label;                      // 显示名称，供图例/界面使用
    QString unit;                       // 物理单位，如 "mm"
    quint64 modelRevision = 0;          // 绑定的模型版本，防止旧数据套用到新模型
    QMap<core::PointId, double> values; // 键为 VTK 点 ID，值为该点的标量值
};
struct ScalarColorRange {
    double dataMinimum = 0.0; // After Signed/Absolute, before normalization.
    double dataMaximum = 0.0;
    double lookupMinimum = 0.0;
    double lookupMaximum = 1.0;
};

// 相机环境相关
struct CameraPose {
    std::array<double, 3> positionMm{{0, 0, 1}};
    std::array<double, 3> focalPointMm{{0, 0, 0}};
    std::array<double, 3> viewUp{{0, 1, 0}};
};


// 关键点相关
struct KeyPointDefinition {
    vtkIdType pointId = -1;
    QString label;
};

enum class DisplayedPointSource { Model, External };
enum class KeyPointShape { Sphere, Cube };

struct KeyPointOrientation {
    // Active rotation from marker-local axes to the scene's world axes.
    // Identity is the default when no orientation is supplied.
    std::array<double, 4> quaternionWxyz{{1.0, 0.0, 0.0, 0.0}};

    // Input is roll X, pitch Y, yaw Z in degrees. R = Rz(yaw) * Ry(pitch) * Rx(roll).
    static KeyPointOrientation fromEulerDegrees(const std::array<double, 3> &xyzDegrees);
    bool isValid() const;
    std::array<double, 3> toEulerDegrees() const;
};

struct KeyPointAxesSettings {
    std::array<bool, 3> visible{{true, true, true}}; // X, Y, Z.
    // Applied in cube-local coordinates before the cube's live orientation.
    std::array<double, 3> initialEulerDegrees{{0.0, 0.0, 0.0}};
};

// Model points follow the deformed mesh; external points follow calculated deformation when
// inside the active reconstruction domain and fall back to their fixed coordinates otherwise.
// An external ID must not identify a vertex in the current model.
struct DisplayedPointDefinition {
    vtkIdType pointId = -1;
    DisplayedPointSource source = DisplayedPointSource::Model;
    std::array<double, 3> positionMm{{0.0, 0.0, 0.0}};
    QString label;
    double cubeSideLengthMm = 0.0; // Zero uses twice the displayed style radius.
    KeyPointOrientation orientation;
    quint8 imuAddress = 0; // Optional live pose source. Zero leaves the point unlinked.
};

struct KeyPointActors {
    vtkIdType pointId = -1;
    QString text;
    vtkSmartPointer<vtkSphereSource> sphereSource;
    vtkSmartPointer<vtkCubeSource> cubeSource;
    vtkSmartPointer<vtkActor> marker;
    vtkSmartPointer<vtkBillboardTextActor3D> label;
    vtkSmartPointer<vtkPropAssembly> axes;
    std::array<vtkSmartPointer<vtkActor>, 3> axisArrows;
    std::array<vtkSmartPointer<vtkBillboardTextActor3D>, 3> axisLabels;
    std::array<std::array<double, 3>, 3> axisDirections{};
    KeyPointShape shape = KeyPointShape::Sphere;
    KeyPointOrientation orientation;
    QString poseText;
};

// 拾取点相关
struct PickedPointInfo {
    vtkIdType pointId = -1;
    std::array<double, 3> originalPositionMm{{0.0, 0.0, 0.0}};
    std::array<double, 3> displayPositionMm{{0.0, 0.0, 0.0}};
    std::array<double, 3> displacementMm{{0.0, 0.0, 0.0}}; // Unscaled physical displacement.
    bool valid = false;
};

} // namespace visualization
} // namespace fosd

Q_DECLARE_METATYPE(fosd::core::ModelDataPtr)
Q_DECLARE_METATYPE(fosd::visualization::ScalarField)
Q_DECLARE_METATYPE(fosd::visualization::ColorRangeMode)
Q_DECLARE_METATYPE(fosd::visualization::ScalarMappingMode)
Q_DECLARE_METATYPE(fosd::visualization::ScalarValueMode)
Q_DECLARE_METATYPE(fosd::visualization::ScalarColorSettings)
Q_DECLARE_METATYPE(fosd::visualization::PointScalarField)
Q_DECLARE_METATYPE(fosd::visualization::CameraPreset)
Q_DECLARE_METATYPE(fosd::visualization::KeyPointDefinition)
Q_DECLARE_METATYPE(fosd::visualization::KeyPointStyle)
Q_DECLARE_METATYPE(fosd::visualization::KeyPointShape)
Q_DECLARE_METATYPE(fosd::visualization::KeyPointOrientation)
Q_DECLARE_METATYPE(fosd::visualization::KeyPointAxesSettings)
Q_DECLARE_METATYPE(fosd::visualization::PickingSettings)
Q_DECLARE_METATYPE(fosd::visualization::PickedPointInfo)
