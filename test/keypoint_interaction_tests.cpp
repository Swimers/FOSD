#include "ParameterTestIsolation.h"
#include "visualization/marker/KeyPointCreator.h"
#include "visualization/marker/KeyPointManager.h"
#include "visualization/interaction/PointPicker.h"
#include "visualization/interaction/ModelInteractorStyle.h"
#include "visualization/VisualizationControl.h"
#include <QtTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QFile>
#include <cmath>
#include <limits>
#include <vtkActor.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkCubeSource.h>
#include <vtkMapper.h>
#include <vtkProperty.h>
#include <vtkSphereSource.h>
#include <vtkTextProperty.h>
#include <vtkRenderer.h>
#include <vtkPropCollection.h>
#include <vtkPropAssembly.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkAutoInit.h>
VTK_MODULE_INIT(vtkRenderingOpenGL2);
VTK_MODULE_INIT(vtkInteractionStyle);
VTK_MODULE_INIT(vtkRenderingFreeType);
using namespace fosd;
using namespace fosd::visualization;
namespace {
core::MeshGeometryPtr model() {
    return std::make_shared<const core::MeshGeometry>(core::MeshGeometry::fromPoints(
        {{0, {100, 0, 0}}, {1, {700, 50, 0}}, {2, {1300, 0, 0}}}));
}

vtkSmartPointer<vtkPolyData> mesh() {
    auto data = vtkSmartPointer<vtkPolyData>::New();
    auto points = vtkSmartPointer<vtkPoints>::New();
    const auto original = model();
    for (const auto &xyz : original->positionsMm)
        points->InsertNextPoint(xyz[0], xyz[1], xyz[2]);
    data->SetPoints(points);
    return data;
}

KeyPointDefinition definition(vtkIdType id, const QString &label = {}) {
    KeyPointDefinition p;
    p.pointId = id;
    p.label = label;
    return p;
}

DisplayedPointDefinition display(vtkIdType id) {
    DisplayedPointDefinition point;
    point.pointId = id;
    return point;
}

std::array<double, 16> markerTransform(vtkActor *actor) {
    std::array<double, 16> matrix;
    actor->GetMatrix(matrix.data());
    return matrix;
}
} // namespace
class KeyPointInteractionTests final : public QObject {
    Q_OBJECT
    ParameterTestIsolation m_parameterIsolation;
private slots:
    void init() {
        m_parameterIsolation.reset();
    }

    void creator() {
        KeyPointStyle style;
        auto actors = KeyPointCreator::create(42, {{1, 2, 3}}, "tip", style);
        QVERIFY(actors.marker);
        QVERIFY(actors.label);
        QCOMPARE(actors.pointId, vtkIdType(42));
        QCOMPARE(actors.sphereSource->GetRadius(), 5.0);
        QVERIFY(QString::fromUtf8(actors.label->GetInput()).startsWith("tip\nX: 1"));
        QCOMPARE(actors.marker->GetPosition()[0], 1.0);
        QCOMPARE(actors.label->GetPosition()[2], 11.0);
        QVERIFY(!actors.marker->GetPickable());
        QVERIFY(!actors.label->GetPickable());
        style.radiusMm = 9;
        style.fontSize = 21;
        style.labelOffsetMm = {{3, 4, 5}};
        KeyPointCreator::configure(actors, style, KeyPointShape::Sphere);
        KeyPointCreator::setPosition(actors, {{7, 8, 9}}, style);
        QCOMPARE(actors.sphereSource->GetRadius(), 9.0);
        QCOMPARE(actors.label->GetPosition()[0], 10.0);
        QCOMPARE(actors.label->GetTextProperty()->GetFontSize(), 21);
        style.radiusMm = -1;
        QVERIFY(!KeyPointCreator::validateStyle(style));
        QVERIFY(!KeyPointCreator::create(1, {{0, 0, 0}}, {}, style).marker);
    }

    void cubeUsesLocalAxesAndAbsoluteOrientation() {
        KeyPointStyle style;
        auto actors = KeyPointCreator::create(42, {{1, 2, 3}}, "imu", style, KeyPointShape::Cube, 12.0);
        QVERIFY(actors.marker && actors.cubeSource && actors.label);
        QCOMPARE(actors.cubeSource->GetXLength(), 12.0);
        QCOMPARE(actors.cubeSource->GetYLength(), 12.0);
        QCOMPARE(actors.cubeSource->GetZLength(), 12.0);
        QCOMPARE(vtkCubeSource::SafeDownCast(actors.marker->GetMapper()->GetInputAlgorithm()),
                 actors.cubeSource.GetPointer());
        QVERIFY(!actors.marker->GetPickable() && !actors.marker->GetUseBounds());
        QCOMPARE(markerTransform(actors.marker)[0], 1.0);

        const auto euler = KeyPointOrientation::fromEulerDegrees({{90.0, 0.0, 90.0}});
        KeyPointCreator::setOrientation(actors, KeyPointShape::Cube, euler);
        const double rotation[3][3] = {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}};
        auto matrix = markerTransform(actors.marker);
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j)
                QVERIFY(std::abs(matrix[4 * i + j] - rotation[i][j]) < 1e-12);
            QCOMPARE(matrix[4 * i + 3], double(i + 1));
        }
        QCOMPARE(actors.label->GetPosition()[2], 11.0);

        KeyPointOrientation quaternion;
        quaternion.quaternionWxyz = {{-2.0, -2.0, 0.0, 0.0}};
        KeyPointCreator::setOrientation(actors, KeyPointShape::Cube, quaternion);
        matrix = markerTransform(actors.marker);
        QVERIFY(std::abs(matrix[0] - 1.0) < 1e-12);
        QVERIFY(std::abs(matrix[9] - 1.0) < 1e-12);
        KeyPointCreator::setOrientation(actors, KeyPointShape::Cube, {});
        matrix = markerTransform(actors.marker);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                QCOMPARE(matrix[4 * i + j], i == j ? 1.0 : 0.0);
    }

    void cubeAxesFollowLocalRotationAndKeepPoseLabel() {
        KeyPointStyle style;
        auto actors = KeyPointCreator::create(42, {{1, 2, 3}}, "imu", style, KeyPointShape::Cube, 12.0);
        QVERIFY(actors.axes && !actors.axes->GetPickable() && !actors.axes->GetUseBounds());
        QCOMPARE(actors.axes->GetParts()->GetNumberOfItems(), 6);
        const double length = 15.0;
        for (int axis = 0; axis < 3; ++axis) {
            QVERIFY(actors.axisArrows[axis]->GetVisibility() && actors.axisLabels[axis]->GetVisibility());
            const auto matrix = markerTransform(actors.axisArrows[axis]);
            QVERIFY(std::abs(matrix[axis * 4] - length) < 1e-12);
        }

        auto pose = KeyPointOrientation::fromEulerDegrees({{0, 0, 90}});
        KeyPointAxesSettings settings;
        settings.initialEulerDegrees = {{90, 0, 0}};
        KeyPointCreator::setOrientation(actors, KeyPointShape::Cube, pose, settings);
        const int worldAxis[3] = {1, 2, 0}; // Rz(90) * Rx(90) maps X to Y, Y to Z, Z to X.
        for (int axis = 0; axis < 3; ++axis) {
            const auto matrix = markerTransform(actors.axisArrows[axis]);
            for (int row = 0; row < 3; ++row)
                QVERIFY(std::abs(matrix[4 * row] - (row == worldAxis[axis] ? length : 0.0)) < 1e-12);
        }
        QVERIFY(std::abs(markerTransform(actors.marker)[4] - 1.0) < 1e-12);
        const auto label = QString::fromUtf8(actors.label->GetInput());
        QVERIFY(label.startsWith("imu (ID 42)\nX: 1.00"));
        QVERIFY(label.contains("Roll: 0.0  Pitch: 0.0  Yaw: 90.0 deg"));

        for (int mask = 0; mask < 8; ++mask) {
            for (int axis = 0; axis < 3; ++axis)
                settings.visible[axis] = (mask & (1 << axis)) != 0;
            KeyPointCreator::configureAxes(actors, settings);
            for (int axis = 0; axis < 3; ++axis) {
                QCOMPARE(bool(actors.axisArrows[axis]->GetVisibility()), settings.visible[axis]);
                QCOMPARE(bool(actors.axisLabels[axis]->GetVisibility()), settings.visible[axis]);
            }
        }
        KeyPointCreator::setPosition(actors, {{7, 8, 9}}, style);
        QCOMPARE(actors.axisArrows[0]->GetPosition()[1], 8.0);
        QVERIFY(std::abs(actors.axisLabels[0]->GetPosition()[1] - (8.0 + length * 1.08)) < 1e-12);
        QVERIFY(QString::fromUtf8(actors.label->GetInput()).contains("Yaw: 90.0"));

        const auto singular = KeyPointOrientation::fromEulerDegrees({{30, 90, 60}});
        const auto angles = singular.toEulerDegrees();
        QCOMPARE(angles[0], 0.0);
        QCOMPARE(angles[1], 90.0);
        QVERIFY(std::abs(angles[2] - 30.0) < 1e-12);
    }

    void markerShapeSwitchPreservesActorsAndData() {
        auto renderer = vtkSmartPointer<vtkRenderer>::New();
        auto data = mesh();
        KeyPointManager manager;
        manager.setRenderer(renderer);
        manager.setModel(model(), data);
        auto sensor = display(0);
        sensor.cubeSideLengthMm = 12.0;
        sensor.orientation = KeyPointOrientation::fromEulerDegrees({{0, 0, 90}});
        QVERIFY(manager.setDisplayedPoints({sensor, display(2)}));
        QVERIFY(manager.setSelectedPoint(0));
        auto *props = renderer->GetViewProps();
        QVector<vtkActor *> markers;
        props->InitTraversal();
        while (auto *prop = props->GetNextProp()) {
            if (auto *marker = vtkActor::SafeDownCast(prop))
                markers.append(marker);
        }
        QCOMPARE(markers.size(), 3);
        const auto markerInput = [](vtkActor *marker) { return marker->GetMapper()->GetInputAlgorithm(); };
        for (auto *marker : markers)
            QVERIFY(vtkSphereSource::SafeDownCast(markerInput(marker)));

        manager.setVisible(false);
        QVERIFY(manager.setShape(KeyPointShape::Cube));
        QCOMPARE(props->GetNumberOfItems(), 8);
        const auto visibleTriads = [props] {
            int count = 0;
            props->InitTraversal();
            while (auto *prop = props->GetNextProp())
                if (vtkPropAssembly::SafeDownCast(prop) && prop->GetVisibility())
                    ++count;
            return count;
        };
        QCOMPARE(visibleTriads(), 0);
        QCOMPARE(markers[2]->GetProperty()->GetRepresentation(), VTK_SURFACE);
        manager.setVisible(true);
        QCOMPARE(visibleTriads(), 2);
        QCOMPARE(markers[2]->GetProperty()->GetRepresentation(), VTK_WIREFRAME);
        manager.setVisible(false);
        auto *sensorCube = vtkCubeSource::SafeDownCast(markerInput(markers[0]));
        auto *defaultCube = vtkCubeSource::SafeDownCast(markerInput(markers[1]));
        QVERIFY(sensorCube && defaultCube);
        QCOMPARE(sensorCube->GetXLength(), 12.0);
        QCOMPARE(defaultCube->GetXLength(), 10.0);
        QVERIFY(vtkSphereSource::SafeDownCast(markerInput(markers[2])));
        QVERIFY(!markers[0]->GetVisibility() && !markers[1]->GetVisibility());
        QVERIFY(markers[2]->GetVisibility());
        QVERIFY(std::abs(markerTransform(markers[0])[4] - 1.0) < 1e-12);
        QCOMPARE(markerTransform(markers[2])[4], 0.0);
        QCOMPARE(markerTransform(markers[1])[0], 1.0);

        auto invalid = sensor;
        invalid.cubeSideLengthMm = -2.0;
        QVERIFY(!manager.setDisplayedPoints({invalid}));
        auto badPose = KeyPointOrientation::fromEulerDegrees({{0, 0, std::numeric_limits<double>::infinity()}});
        QVERIFY(!manager.setDisplayedPointOrientation(0, badPose));
        QVERIFY(manager.displayedPoints()[0].orientation.quaternionWxyz == sensor.orientation.quaternionWxyz);
        const auto next = KeyPointOrientation::fromEulerDegrees({{0, 90, 0}});
        QVERIFY(manager.setDisplayedPointOrientation(0, next));
        auto selectionStyle = manager.selectionStyle();
        selectionStyle.radiusMm = 8.0;
        QVERIFY(manager.setSelectionStyle(selectionStyle));
        auto *selectionSphere = vtkSphereSource::SafeDownCast(markerInput(markers[2]));
        QVERIFY(selectionSphere);
        QCOMPARE(selectionSphere->GetRadius(), 8.0);
        data->GetPoints()->SetPoint(0, 111, 222, 333);
        manager.updatePositions();
        QCOMPARE(markers[0]->GetPosition()[0], 111.0);
        QVERIFY(std::abs(markerTransform(markers[0])[8] + 1.0) < 1e-12);

        QVERIFY(manager.setShape(KeyPointShape::Sphere));
        QCOMPARE(props->GetNumberOfItems(), 6);
        for (auto *marker : markers) {
            QVERIFY(vtkSphereSource::SafeDownCast(markerInput(marker)));
            QCOMPARE(markerTransform(marker)[0], 1.0);
        }
        QVERIFY(manager.setShape(KeyPointShape::Cube));
        QVERIFY(std::abs(markerTransform(markers[0])[8] + 1.0) < 1e-12);
        QVERIFY(manager.setDisplayedPointOrientation(0, {}));
        QCOMPARE(markerTransform(markers[0])[0], 1.0);
        QCOMPARE(markerTransform(markers[2])[0], 1.0);

        manager.setVisible(true);
        QVERIFY(manager.setSelectedPoint(1)); // Key point 1 is absent from the displayed list.
        QCOMPARE(props->GetNumberOfItems(), 8);
        auto *newSelection = vtkActor::SafeDownCast(props->GetItemAsObject(6));
        QVERIFY(newSelection);
        QVERIFY(vtkSphereSource::SafeDownCast(markerInput(newSelection)));
        QCOMPARE(newSelection->GetProperty()->GetRepresentation(), VTK_SURFACE);
    }
    void managerLifecycle() {
        auto first = vtkSmartPointer<vtkRenderer>::New(),
             second = vtkSmartPointer<vtkRenderer>::New();
        auto data = mesh();
        KeyPointManager manager;
        manager.setRenderer(first);
        manager.setModel(model(), data);
        QCOMPARE(manager.keyPoints().size(), 3);
        QVERIFY(manager.contains(1));
        QVERIFY(manager.displayedPoints().isEmpty());
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 0);
        QVERIFY(manager.setKeyPoints({definition(0, "root"), definition(2, "tip")}));
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 0);
        QVERIFY(manager.setDisplayedPoints({display(0), display(2)}));
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 4);
        QVERIFY(!manager.setKeyPoints({definition(0), definition(0)}));
        QCOMPARE(manager.keyPoints().size(), 2);
        QVERIFY(!manager.setKeyPoints({definition(99)}));
        QVERIFY(manager.setSelectedPoint(0));
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 6);
        QVERIFY(manager.setSelectedPoint(0));
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 6);
        manager.clearSelection();
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 4);
        manager.setVisible(false);
        auto *props = first->GetViewProps();
        props->InitTraversal();
        while (auto *prop = props->GetNextProp())
            QVERIFY(!prop->GetVisibility());
        manager.setVisible(true);
        auto style = manager.style();
        style.labelsVisible = false;
        QVERIFY(manager.setStyle(style));
        data->GetPoints()->SetPoint(0, 111, 222, 333);
        data->Modified();
        manager.updatePositions();
        props->InitTraversal();
        bool found = false;
        while (auto *prop = props->GetNextProp())
            if (auto *sphere = vtkActor::SafeDownCast(prop)) {
                if (sphere->GetPosition()[0] == 111) {
                    found = true;
                    QCOMPARE(sphere->GetPosition()[2], 333.0);
                }
            }
        QVERIFY(found);
        manager.setRenderer(second);
        QCOMPARE(first->GetViewProps()->GetNumberOfItems(), 0);
        QCOMPARE(second->GetViewProps()->GetNumberOfItems(), 4);
        manager.setRenderer(second);
        QCOMPARE(second->GetViewProps()->GetNumberOfItems(), 4);
        manager.setModel({}, nullptr);
        QCOMPARE(second->GetViewProps()->GetNumberOfItems(), 0);
    }
    void selectionAndLocator() {
        auto data = mesh();
        KeyPointManager manager;
        manager.setModel(model(), data);
        QVERIFY(manager.setKeyPoints({definition(0), definition(2)}));
        PointPicker picker;
        picker.setKeyPointManager(&manager);
        picker.setMesh(data, model());
        QSignalSpy picked(&picker, &PointPicker::pointPicked),
            updated(&picker, &PointPicker::selectionUpdated);
        auto info = picker.selectPoint(2);
        QVERIFY(info.valid);
        QCOMPARE(info.pointId, vtkIdType(2));
        QCOMPARE(info.originalPositionMm[0], 1300.0);
        core::CalculationResult result;
        result.meshGeometry = model();
        result.flatDisplacementsMm = {0, 0, 0, 0, 0, 0, 2, 3, 4};
        picker.setResult(std::make_shared<const core::CalculationResult>(result));
        data->GetPoints()->SetPoint(2, 1304, 6, 8);
        data->GetPoints()->Modified();
        picker.refreshSelection();
        info = picker.selection();
        QCOMPARE(info.displacementMm[0], 2.0);
        QCOMPARE(info.displayPositionMm[0], 1304.0);
        QCOMPARE(updated.count(), 1);
        const auto nearby = picker.nearbyPoints({{100, 0, 0}}, 1);
        QCOMPARE(data->GetPoint(0)[0], 100.0);
        QCOMPARE(nearby.size(), 1);
        QCOMPARE(nearby.value(0), vtkIdType(0));
        data->GetPoints()->SetPoint(0, 1500, 0, 0);
        data->GetPoints()->Modified();
        data->Modified();
        QVERIFY(picker.nearbyPoints({{100, 0, 0}}, 1).isEmpty());
        const auto movedNearby = picker.nearbyPoints({{1500, 0, 0}}, 1);
        QCOMPARE(movedNearby.size(), 1);
        QCOMPARE(movedNearby.value(0), vtkIdType(0));
        picker.cameraInteractionStarted();
        QVERIFY(picker.selection().valid);
        auto settings = picker.settings();
        QVERIFY(manager.setKeyPoints({definition(0)}));
        picker.refreshSelection();
        QVERIFY(!picker.selectPoint(2).valid); // Cannot bypass membership with onlyKeyPoints=false.
        settings.onlyKeyPoints = true;
        QVERIFY(picker.setSettings(settings));
        QVERIFY(!picker.selection().valid);
        QVERIFY(!picker.selectPoint(2).valid);
        QVERIFY(picker.selectPoint(0).valid);
        settings.clearOnCameraInteraction = true;
        QVERIFY(picker.setSettings(settings));
        picker.cameraInteractionStarted();
        QVERIFY(!picker.selection().valid);
        settings.tolerance = -1;
        QVERIFY(!picker.setSettings(settings));
        QVERIFY(picker.settings().tolerance > 0);
        settings = picker.settings();
        settings.enabled = false;
        QVERIFY(picker.setSettings(settings));
        QVERIFY(!picker.selectPoint(0).valid);
        QCOMPARE(manager.keyPoints().size(), 1);
        QVERIFY(picked.count() > 0);
        picker.setMesh(nullptr, {});
    }
    void dragDoesNotDispatchClick() {
        auto data = mesh();
        KeyPointManager manager;
        manager.setModel(model(), data);
        PointPicker picker;
        picker.setKeyPointManager(&manager);
        picker.setMesh(data, model());
        auto interactor = vtkSmartPointer<vtkRenderWindowInteractor>::New();
        auto style = vtkSmartPointer<ModelInteractorStyle>::New();
        style->setPointPicker(&picker);
        style->SetInteractor(interactor);
        style->setCameraLocked(true);
        QVERIFY(picker.selectPoint(0).valid);
        QSignalSpy events(&picker, &PointPicker::pointPicked);
        interactor->SetEventPosition(10, 10);
        style->OnLeftButtonDown();
        interactor->SetEventPosition(40, 40);
        style->OnMouseMove();
        interactor->SetEventPosition(10, 10);
        style->OnLeftButtonUp();
        QCOMPARE(events.count(), 0);
        QVERIFY(picker.selection().valid); // Moving out and back is a drag.
        style->OnLeftButtonDown();
        style->OnLeftButtonUp();
        QCOMPARE(events.count(), 1); // A click attempts a pick (no renderer -> clear).
        style->SetInteractor(nullptr);
    }
    void controlDeformationAndReset() {
        QTemporaryDir directory;
        QFile file(directory.filePath("test.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 100 0 0\nvertex 700 50 "
                   "0\nvertex 1300 0 0\nendloop\nendfacet\nendsolid t\n");
        file.close();
        VisualizationControl control;
        QVERIFY(control.loadModel(file.fileName()));
        QCOMPARE(control.keyPoints().size(), 3);
        QVERIFY(control.displayedPoints().isEmpty());
        control.setExpectedModelRevision(7);
        QVERIFY(control.setKeyPoints({definition(0), definition(2)}));
        auto external = display(100);
        external.source = DisplayedPointSource::External;
        external.positionMm = {{50, 60, 70}};
        QVERIFY(control.setDisplayedPoints({display(2), external}));
        QVERIFY(control.selectPoint(2).valid);
        core::CalculationResult result;
        result.revision = 1;
        result.modelRevision = 7;
        result.meshGeometry = control.originalGeometry();
        result.flatDisplacementsMm = {1, 2, 3, 2, 3, 4, 3, 4, 5};
        control.applyResult(std::make_shared<const core::CalculationResult>(result));
        auto info = control.selectedPoint();
        QCOMPARE(info.displacementMm[0], 3.0);
        QCOMPARE(info.displayPositionMm[0], info.originalPositionMm[0] + 3);
        QCOMPARE(control.displayedPointInfos()[0].displayPositionMm[0], info.displayPositionMm[0]);
        QCOMPARE(control.displayedPointInfos()[1].displayPositionMm[0], 50.0);
        QCOMPARE(control.displayedPointInfos()[1].displacementMm[0], 0.0);
        control.setDeformationScale(10);
        info = control.selectedPoint();
        QCOMPARE(info.displayPositionMm[0], info.originalPositionMm[0] + 30);
        QCOMPARE(info.displacementMm[0], 3.0);
        QCOMPARE(control.displayedPointInfos()[0].displayPositionMm[0], info.displayPositionMm[0]);
        QCOMPARE(control.displayedPointInfos()[0].displacementMm[0], 3.0);
        QCOMPARE(control.displayedPointInfos()[1].displayPositionMm[0], 50.0);
        control.resetDeformation();
        info = control.selectedPoint();
        QVERIFY(info.valid);
        QCOMPARE(info.displacementMm[0], 0.0);
        QCOMPARE(info.displayPositionMm[0], info.originalPositionMm[0]);
        auto invalid = control.keyPointStyle();
        invalid.radiusMm = -1;
        QVERIFY(!control.setKeyPointStyle(invalid));
        QCOMPARE(control.keyPointStyle().radiusMm, 5.0);
        control.clearSelection();
        QVERIFY(!control.selectedPoint().valid);
        QCOMPARE(control.keyPoints().size(), 2);
        QVERIFY(control.selectPoint(2).valid);
        QVERIFY(control.setKeyPoints({definition(0)}));
        QVERIFY(!control.selectedPoint().valid);
        QCOMPARE(control.displayedPoints().size(), 1);
        QCOMPARE(control.displayedPoints()[0].pointId, vtkIdType(100));
        control.unloadModel();
        QVERIFY(control.keyPoints().isEmpty());
        QVERIFY(control.displayedPoints().isEmpty());
        QVERIFY(!control.selectedPoint().valid);
    }

    void markerControlExposesGlobalShapeAndPose() {
        VisualizationControl control;
        QCOMPARE(control.keyPointShape(), KeyPointShape::Sphere);
        QSignalSpy shapes(&control, &VisualizationControl::keyPointShapeChanged);
        QSignalSpy updates(&control, &VisualizationControl::displayedPointsUpdated);
        auto sensor = display(80);
        sensor.source = DisplayedPointSource::External;
        sensor.positionMm = {{150, 210, 0}};
        QVERIFY(control.setDisplayedPoints({sensor}));
        QVERIFY(control.setKeyPointShape(KeyPointShape::Cube));
        QCOMPARE(control.keyPointShape(), KeyPointShape::Cube);
        QSignalSpy axes(&control, &VisualizationControl::keyPointAxesSettingsChanged);
        auto axesSettings = control.keyPointAxesSettings();
        axesSettings.visible = {{false, true, false}};
        axesSettings.initialEulerDegrees = {{10, 20, 30}};
        QVERIFY(control.setKeyPointAxesSettings(axesSettings));
        QCOMPARE(axes.size(), 1);
        QVERIFY(control.keyPointAxesSettings().visible == axesSettings.visible);
        axesSettings.initialEulerDegrees[0] = std::numeric_limits<double>::infinity();
        QVERIFY(!control.setKeyPointAxesSettings(axesSettings));
        QCOMPARE(axes.size(), 1);
        QCOMPARE(control.keyPointAxesSettings().initialEulerDegrees[0], 10.0);
        QCOMPARE(shapes.size(), 1);
        QVERIFY(control.setKeyPointShape(KeyPointShape::Cube));
        QCOMPARE(shapes.size(), 1);
        QVERIFY(!control.setKeyPointShape(static_cast<KeyPointShape>(-1)));
        QCOMPARE(control.keyPointShape(), KeyPointShape::Cube);
        KeyPointOrientation pose;
        pose.quaternionWxyz = {{1, 0, 0, 1}};
        QVERIFY(!control.setDisplayedPointOrientation(81, pose));
        QVERIFY(control.setDisplayedPointOrientation(80, pose));
        QCOMPARE(updates.size(), 1);
        QVERIFY(control.displayedPoints()[0].orientation.quaternionWxyz == pose.quaternionWxyz);
        QVERIFY(control.displayedPointInfos()[0].displayPositionMm == sensor.positionMm);
    }

    void displayedConstraintsAndFixedCoordinates() {
        auto renderer = vtkSmartPointer<vtkRenderer>::New();
        auto data = mesh();
        KeyPointManager manager;
        manager.setRenderer(renderer);
        manager.setModel(model(), data);
        QVERIFY(manager.setKeyPoints({definition(0)}));
        auto external = display(99);
        external.source = DisplayedPointSource::External;
        external.positionMm = {{2000, 3000, 4000}};
        QVERIFY(manager.setDisplayedPoints({display(0), external}));
        QCOMPARE(renderer->GetViewProps()->GetNumberOfItems(), 4);
        QVERIFY(!manager.setDisplayedPoints({display(1)}));
        QVERIFY(!manager.setSelectedPoint(1));
        QVERIFY(!manager.setSelectedPoint(99));
        auto impostor = external;
        impostor.pointId = 1;
        QVERIFY(!manager.setDisplayedPoints({impostor}));
        external.positionMm[0] = std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!manager.setDisplayedPoints({external}));
        QVERIFY(!manager.setDisplayedPoints({display(0), display(0)}));
        QCOMPARE(manager.displayedPoints().size(), 2);
        QCOMPARE(renderer->GetViewProps()->GetNumberOfItems(), 4);
        QVERIFY(manager.setSelectedPoint(0));
        data->GetPoints()->SetPoint(0, 111, 222, 333);
        data->Modified();
        manager.updatePositions();
        auto *props = renderer->GetViewProps();
        props->InitTraversal();
        int movedSpheres = 0, fixedSpheres = 0, updatedLabels = 0;
        while (auto *prop = props->GetNextProp()) {
            if (auto *sphere = vtkActor::SafeDownCast(prop)) {
                if (sphere->GetPosition()[0] == 111)
                    ++movedSpheres;
                if (sphere->GetPosition()[0] == 2000)
                    ++fixedSpheres;
            }
            if (auto *label = vtkBillboardTextActor3D::SafeDownCast(prop))
                if (QString::fromUtf8(label->GetInput()).contains("X: 111"))
                    ++updatedLabels;
        }
        QCOMPARE(movedSpheres, 2); // Selected and persistent markers refresh independently.
        QCOMPARE(fixedSpheres, 1);
        QCOMPARE(updatedLabels, 2);
        manager.setVisible(false);
        QCOMPARE(renderer->GetViewProps()->GetNumberOfItems(), 6);
        manager.clearSelection();
        QCOMPARE(renderer->GetViewProps()->GetNumberOfItems(), 4);
        QVERIFY(manager.setKeyPoints({}));
        QCOMPARE(manager.displayedPoints().size(), 1); // External display survives key edits.
        QCOMPARE(renderer->GetViewProps()->GetNumberOfItems(), 2);
    }

    void externalPointsFollowDeformationAndScale() {
        QTemporaryDir directory;
        QFile file(directory.filePath("plate.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 50 110 0\n"
                   "vertex 250 110 0\nvertex 250 310 0\nendloop\nendfacet\nendsolid t\n");
        file.close();

        VisualizationControl control;
        QVERIFY(control.loadModel(file.fileName()));
        control.setExpectedModelRevision(5);

        auto inDomain = display(5000);
        inDomain.source = DisplayedPointSource::External;
        inDomain.positionMm = {{150.0, 210.0, 2.0}};
        auto outOfDomain = display(5001);
        outOfDomain.source = DisplayedPointSource::External;
        outOfDomain.positionMm = {{2000.0, 3000.0, 4.0}};
        QVERIFY(control.setDisplayedPoints({inDomain, outOfDomain}));

        // 1. Displacement mode with scaling.
        core::CalculationResult disp;
        disp.revision = 1;
        disp.modelRevision = 5;
        disp.meshGeometry = control.originalGeometry();
        disp.flatDisplacementsMm = {0, 0, 1, 0, 0, 2, 0, 0, 3};
        disp.externalDisplacementsMm = {{5000, {1.5, -2.0, 10.0}}};
        control.applyResult(std::make_shared<const core::CalculationResult>(disp));

        auto infos = control.displayedPointInfos();
        QCOMPARE(infos.size(), 2);
        QCOMPARE(infos[0].originalPositionMm[2], 2.0);
        QCOMPARE(infos[0].displacementMm[2], 10.0);
        QCOMPARE(infos[0].displayPositionMm[0], 151.5);
        QCOMPARE(infos[0].displayPositionMm[1], 208.0);
        QCOMPARE(infos[0].displayPositionMm[2], 12.0);
        QCOMPARE(infos[1].displayPositionMm[0], 2000.0);
        QCOMPARE(infos[1].displacementMm[2], 0.0);

        control.setDeformationScale(2.0);
        infos = control.displayedPointInfos();
        QCOMPARE(infos[0].displayPositionMm[0], 153.0);
        QCOMPARE(infos[0].displayPositionMm[1], 206.0);
        QCOMPARE(infos[0].displayPositionMm[2], 22.0);
        QCOMPARE(infos[0].displacementMm[2], 10.0); // Unscaled physical displacement.

        // A nonfinite external sample must not retain the last valid displacement.
        disp.revision = 2;
        disp.externalDisplacementsMm[5000][2] = std::numeric_limits<double>::quiet_NaN();
        control.applyResult(std::make_shared<const core::CalculationResult>(disp));
        infos = control.displayedPointInfos();
        QCOMPARE(infos.size(), 2);
        QVERIFY(infos[0].displayPositionMm == inDomain.positionMm);
        QCOMPARE(infos[0].displacementMm[2], 0.0);
        QCOMPARE(infos[1].displayPositionMm[2], 4.0);

        // A subsequent valid frame still uses the current display scale.
        disp.revision = 3;
        disp.externalDisplacementsMm[5000] = {0.0, 0.0, 15.25};
        control.applyResult(std::make_shared<const core::CalculationResult>(disp));
        infos = control.displayedPointInfos();
        QCOMPARE(infos[0].displacementMm[2], 15.25);
        QCOMPARE(infos[0].displayPositionMm[2], 32.5);

        // Reset deformation returns external markers to their fixed coordinates.
        control.resetDeformation();
        infos = control.displayedPointInfos();
        QCOMPARE(infos[0].displayPositionMm[0], 150.0);
        QCOMPARE(infos[0].displayPositionMm[1], 210.0);
        QCOMPARE(infos[0].displayPositionMm[2], 2.0);
        QCOMPARE(infos[0].displacementMm[2], 0.0);
    }
};
QTEST_GUILESS_MAIN(KeyPointInteractionTests)
#include "keypoint_interaction_tests.moc"
