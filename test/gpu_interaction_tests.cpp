#include "ParameterTestIsolation.h"
#include "config/interfaces/CoreParameters.h"
#include "config/ParameterStore.h"
#include "core/models/DeformationResultAccessor.h"
#include "visualization/VisualizationControl.h"
#include "visualization/interaction/PointPicker.h"
#include "visualization/marker/KeyPointManager.h"
#include "visualization/render/DeformationPolyDataMapper.h"
#include "visualization/render/DeformationRenderer.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <vtkActor.h>
#include <vtkActorCollection.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCommand.h>
#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkSTLWriter.h>
#include <vtkWindowToImageFilter.h>
#include <algorithm>
#include <cmath>

using namespace fosd;
using namespace fosd::visualization;

namespace {
struct PlaneFixture {
    vtkSmartPointer<vtkPolyData> mesh;
    core::MeshGeometryPtr geometry;
    core::CompiledDeformationModelPtr compiled;
};

PlaneFixture makeDeformablePlane(int nx, int ny) {
    PlaneFixture f;
    vtkNew<vtkPoints> pts;
    vtkNew<vtkCellArray> cells;
    auto geometry = std::make_shared<core::MeshGeometry>();
    for (int j = 0; j < ny; ++j) {
        const double y = -100.0 + 200.0 * double(j) / double(std::max(1, ny - 1));
        for (int i = 0; i < nx; ++i) {
            const double x = 1400.0 * double(i) / double(std::max(1, nx - 1));
            const vtkIdType id = pts->InsertNextPoint(x, y, 0.0);
            geometry->pointIds.push_back(core::PointId(id));
            geometry->positionsMm.push_back({x, y, 0.0});
        }
    }
    for (int j = 0; j < ny - 1; ++j) {
        for (int i = 0; i < nx - 1; ++i) {
            const vtkIdType p00 = j * nx + i;
            const vtkIdType p10 = j * nx + (i + 1);
            const vtkIdType p11 = (j + 1) * nx + (i + 1);
            const vtkIdType p01 = (j + 1) * nx + i;
            vtkIdType tri1[3] = {p00, p10, p11};
            vtkIdType tri2[3] = {p00, p11, p01};
            cells->InsertNextCell(3, tri1);
            cells->InsertNextCell(3, tri2);
        }
    }
    f.mesh = vtkSmartPointer<vtkPolyData>::New();
    f.mesh->SetPoints(pts);
    f.mesh->SetPolys(cells);
    if (!geometry->finalizeInPlace())
        return {};
    f.geometry = geometry;

    // Uniform translation in +Z so every vertex shifts cleanly by dof[0] * 10 mm.
    auto c = std::make_shared<core::CompiledDeformationModel>();
    c->algorithmId = QStringLiteral("ShiftZ");
    c->modelRevision = 1;
    c->configurationRevision = 1;
    c->dofCount = 1;
    c->vertexCount = uint32_t(geometry->vertexCount());
    c->maxRowWeightL1 = 10.0;
    c->pointIds.reserve(c->vertexCount);
    c->spans.reserve(c->vertexCount);
    c->constOffset.reserve(c->vertexCount);
    c->entries.reserve(c->vertexCount);
    for (uint32_t i = 0; i < c->vertexCount; ++i) {
        c->pointIds.push_back(core::PointId(i));
        c->spans.push_back({i, 1});
        c->constOffset.push_back({0.0, 0.0, 0.0});
        c->entries.push_back({0, 0.0, 0.0, 10.0});
    }
    f.compiled = c;
    return f;
}

core::CalculationResultPtr makeDeferred(const core::CompiledDeformationModelPtr &compiled,
                                        const core::MeshGeometryPtr &geometry,
                                        double dof0, quint64 rev = 1) {
    auto r = std::make_shared<core::CalculationResult>();
    r->algorithmId = compiled->algorithmId;
    r->modelRevision = compiled->modelRevision;
    r->configurationRevision = compiled->configurationRevision;
    r->revision = rev;
    r->meshGeometry = geometry;
    r->compiledModel = compiled;
    r->nodeDofs = {dof0};
    r->gpuDeferredPoints = true;
    return r;
}

DeformationPolyDataMapper *deformationMapper(vtkRenderWindow *window) {
    auto *renderer = window->GetRenderers()->GetFirstRenderer();
    if (!renderer)
        return nullptr;
    auto *actors = renderer->GetActors();
    actors->InitTraversal();
    while (auto *actor = actors->GetNextActor())
        if (auto *mapper = dynamic_cast<DeformationPolyDataMapper *>(actor->GetMapper()))
            return mapper;
    return nullptr;
}

struct FramePixels {
    size_t lit = 0;
    size_t red = 0;
    size_t blue = 0;
};

FramePixels inspectFrame(vtkRenderWindow *window) {
    vtkNew<vtkWindowToImageFilter> filter;
    filter->SetInput(window);
    filter->ReadFrontBufferOff();
    filter->ShouldRerenderOff(); // Inspect the completed frame without triggering a repair draw.
    filter->Update();
    auto *scalars = filter->GetOutput()->GetPointData()->GetScalars();
    if (!scalars)
        return {};
    const auto *bytes = static_cast<const unsigned char *>(scalars->GetVoidPointer(0));
    const vtkIdType tuples = scalars->GetNumberOfTuples();
    const int comps = scalars->GetNumberOfComponents();
    FramePixels pixels;
    for (vtkIdType i = 0; i < tuples; ++i) {
        const auto *rgb = bytes + i * comps;
        if (rgb[0] > 5 || rgb[1] > 5 || rgb[2] > 5)
            ++pixels.lit;
        if (rgb[0] > rgb[1] + 20 && rgb[0] > rgb[2] + 20)
            ++pixels.red;
        if (rgb[2] > rgb[0] + 20 && rgb[2] > rgb[1] + 20)
            ++pixels.blue;
    }
    return pixels;
}
} // namespace

class GpuInteractionTests final : public QObject {
    Q_OBJECT
private slots:
    void cleanup() {
        qunsetenv("FOSD_FORCE_SHADER_FAIL");
        qunsetenv("FOSD_FORCE_UPLOAD_FAIL_ONCE");
    }

    void hardwarePickingUnderLargeDeformation1x10x50x() {
        qunsetenv("FOSD_FORCE_GPU_TIER");
        qunsetenv("FOSD_FORCE_SHADER_FAIL");

        const auto plane = makeDeformablePlane(20, 10);
        QVERIFY(plane.geometry);
        const auto res = makeDeferred(plane.compiled, plane.geometry, 1.0); // base dz = +10 mm

        DeformationRenderer defRenderer;
        defRenderer.setOriginalMesh(plane.mesh);

        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        window->SetSize(320, 240);
        vtkNew<vtkRenderer> view;
        view->SetBackground(0.0, 0.0, 0.0);
        view->AddActor(defRenderer.actor());
        window->AddRenderer(view);

        // Side-angle camera so +Z deformation shifts the plane vertically across the screen.
        auto *cam = view->GetActiveCamera();
        cam->SetPosition(700.0, -1800.0, 300.0);
        cam->SetFocalPoint(700.0, 0.0, 200.0);
        cam->SetViewUp(0.0, 0.0, 1.0);
        window->Render();

        defRenderer.probeGpuCapabilities(window);
        defRenderer.setGpuPreferred(true);
        QVERIFY(defRenderer.isGpuDeformationActive());

        KeyPointManager keys;
        keys.setRenderer(view);
        keys.setModel(plane.geometry, defRenderer.displayMesh());

        PointPicker picker;
        picker.setRenderer(view);
        picker.setKeyPointManager(&keys);
        picker.setMesh(defRenderer.displayMesh(), plane.geometry, defRenderer.actor());
        PickingSettings pickSettings;
        pickSettings.enabled = true;
        pickSettings.clickTolerancePixels = 4;
        QVERIFY(picker.setSettings(pickSettings));

        const vtkIdType targetId = 5 * 20 + 10; // interior vertex near center of mesh
        std::array<double, 3> orig{}, physical{};
        QVERIFY(plane.geometry->positionById(targetId, orig));
        QVERIFY(core::DeformationResultAccessor::displacementById(*res, targetId, physical));
        QCOMPARE(physical[2], 10.0);

        for (double scale : {1.0, 10.0, 50.0}) {
            defRenderer.setDeformationScale(scale);
            defRenderer.applyResult(res);
            keys.setDeformationScale(scale);
            keys.setResult(res);
            picker.setDeformationScale(scale);
            picker.setResult(res);
            view->ResetCameraClippingRange();
            window->Render();

            // Verify 50x bounds expansion & non-clipped rendering.
            auto *dm = dynamic_cast<DeformationPolyDataMapper *>(defRenderer.mapper());
            QVERIFY(dm);
            double *bounds = dm->GetBounds();
            QVERIFY(bounds != nullptr);
            QVERIFY(bounds[5] >= 10.0 * scale - 1e-6);
            const size_t litPixels = inspectFrame(window).lit;
            QVERIFY2(litPixels > 50, qPrintable(QString("Scale %1x clipped to blank").arg(scale)));

            // Project DEFORMED target vertex to screen coordinates and pick it via vtkHardwareSelector.
            const double expectedZ = orig[2] + scale * 10.0;
            view->SetWorldPoint(orig[0], orig[1], expectedZ, 1.0);
            view->WorldToDisplay();
            double screen[3];
            view->GetDisplayPoint(screen);
            const int sx = int(std::lround(screen[0]));
            const int sy = int(std::lround(screen[1]));

            const auto picked = picker.pick(sx, sy);
            QVERIFY2(picked.valid, qPrintable(QString("Hardware pick missed at scale %1x (%2,%3)")
                                                  .arg(scale)
                                                  .arg(sx)
                                                  .arg(sy)));
            QVERIFY(defRenderer.isGpuDeformationActive());
            QVERIFY(picked.displacementMm == physical);
            QVERIFY(std::abs(picked.displayPositionMm[2] - expectedZ) <= 1e-11);

            // Verify KeyPointManager world position matches exact double coordinate.
            DisplayedPointDefinition dp;
            dp.pointId = picked.pointId;
            dp.source = DisplayedPointSource::Model;
            const auto kpPos = keys.displayPosition(dp);
            QVERIFY(std::abs(kpPos[2] - expectedZ) <= 1e-11);
            qInfo() << "GPU hardware pick scale" << scale << "hit id=" << picked.pointId
                    << "at (" << sx << "," << sy << ") litPixels=" << litPixels;
        }

        // Non-keypoint rejection check
        KeyPointDefinition onlyZero;
        onlyZero.pointId = 0;
        QVERIFY(keys.setKeyPoints({onlyZero}));
        const auto rejected = picker.selectPoint(targetId);
        QVERIFY(!rejected.valid);
    }

    void deferredFrameFallback_data() {
        QTest::addColumn<bool>("failDuringRender");
        QTest::newRow("pre-draw shader failure") << false;
        QTest::newRow("mid-Render upload failure") << true;
    }

    void deferredFrameFallback() {
        QFETCH(bool, failDuringRender);
        qunsetenv("FOSD_FORCE_GPU_TIER");
        qunsetenv("FOSD_FORCE_SHADER_FAIL");
        qunsetenv("FOSD_FORCE_UPLOAD_FAIL_ONCE");
        ParameterTestIsolation settings;
        settings.reset();
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto plane = makeDeformablePlane(8, 4);
        QVERIFY(plane.geometry);
        const auto path = directory.filePath(QStringLiteral("fallback.stl"));
        vtkNew<vtkSTLWriter> writer;
        writer->SetFileName(path.toLocal8Bit().constData());
        writer->SetInputData(plane.mesh);
        QVERIFY(writer->Write() == 1);

        // Keep observers alive until after the control and its VTK objects are destroyed.
        struct MeshUpdates {
            int count = 0;
            void record() { ++count; }
        } meshUpdates;
        int cpuPublications = 0;
        core::CalculationResultPtr cpu;
        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        window->SetSize(320, 240);
        VisualizationControl control(nullptr, window);
        QSignalSpy errors(&control, &VisualizationControl::errorOccurred);
        QVERIFY(control.loadModel(path));
        control.setExpectedModelRevision(1);
        control.setAccelerationMode(QStringLiteral("gpu"));
        control.setDeformationScale(1.0);
        control.setCameraPreset(CameraPreset::Isometric);
        QVERIFY(control.setBackground(0.0, 0.0, 0.0));
        ScalarColorSettings colors;
        colors.enabled = true;
        colors.field = ScalarField::Magnitude;
        colors.mappingMode = ScalarMappingMode::Physical;
        colors.rangeMode = ColorRangeMode::Automatic;
        colors.hueStart = 2.0 / 3.0;
        colors.hueEnd = 0.0;
        QVERIFY(control.setScalarColorSettings(colors));
        QVERIFY(control.isGpuDeformationActive());
        auto *mapper = deformationMapper(window);
        QVERIFY(mapper);

        // STL loading can reorder vertices. Build a color gradient in the loaded vertex order.
        const auto geometry = control.originalGeometry();
        QCOMPARE(geometry->vertexCount(), plane.geometry->vertexCount());
        auto compiled = std::make_shared<core::CompiledDeformationModel>(*plane.compiled);
        for (size_t i = 0; i < geometry->vertexCount(); ++i)
            compiled->entries[i] = {0, 3.0, 4.0, geometry->positionsMm[i][0] / 200.0};
        const auto deferred = makeDeferred(compiled, geometry, 1.0, 17);
        QSignalSpy activeChanges(&control, &VisualizationControl::gpuDeformationActiveChanged);
        QVERIFY(mapper->GetInput() && mapper->GetInput()->GetPoints());
        auto *points = mapper->GetInput()->GetPoints();
        const auto observer = points->AddObserver(vtkCommand::ModifiedEvent, &meshUpdates,
                                                   &MeshUpdates::record);
        connect(&control, &VisualizationControl::displayedPointsUpdated, &control, [&] {
            const auto frame = control.displayedResult();
            if (frame && !frame->gpuDeferredPoints) {
                ++cpuPublications;
                if (!cpu)
                    cpu = frame;
            }
        });

        if (failDuringRender) {
            qputenv("FOSD_FORCE_UPLOAD_FAIL_ONCE", "1");
            control.applyResult(deferred);
            QVERIFY(!qEnvironmentVariableIsSet("FOSD_FORCE_UPLOAD_FAIL_ONCE"));
            QVERIFY(mapper->GetShaderFaulted());
        } else {
            qputenv("FOSD_FORCE_SHADER_FAIL", "1");
            control.setAccelerationMode(QStringLiteral("gpu"));
            QVERIFY(!control.isGpuDeformationActive());
            control.applyResult(deferred);
        }
        QCOMPARE(activeChanges.count(), 1);
        QCOMPARE(activeChanges.at(0).at(0).toBool(), false);
        QVERIFY(!control.isGpuDeformationActive());
        QCOMPARE(errors.count(), 0);
        QCOMPARE(cpuPublications, 1);
        QVERIFY(cpu && cpu == control.displayedResult());
        QVERIFY(deferred->gpuDeferredPoints && deferred->flatDisplacementsMm.empty());
        QVERIFY(core::DeformationResultAccessor::hasFullDisplacements(*cpu, geometry->vertexCount()));
        QCOMPARE(cpu->revision, deferred->revision);
        const auto stats = control.latestStatistics();
        QVERIFY(stats && stats == cpu->statistics);
        QVERIFY(stats->matchesResult(deferred->modelRevision, deferred->configurationRevision,
                                     deferred->revision, core::StatPrecision::Double));
        QCOMPARE(stats->minMagnitudeMm, 5.0);
        QCOMPARE(stats->maxMagnitudeMm, std::sqrt(74.0));

        // A duplicate delivery must not evaluate or publish a second CPU frame.
        control.applyResult(deferred);
        QCOMPARE(cpuPublications, 1);
        points->RemoveObserver(observer);
        QCOMPARE(meshUpdates.count, 1);
        const auto *flat = cpu->flatDisplacementsMm.data();
        for (double scale : {1.0, 25.0}) {
            if (scale != 1.0)
                control.setDeformationScale(scale);
            QVERIFY(control.displayedResult() == cpu);
            QVERIFY(cpu->flatDisplacementsMm.data() == flat);
            QVERIFY(control.latestStatistics() == stats);
            QCOMPARE(control.latestStatistics()->maxMagnitudeMm, std::sqrt(74.0));
            QCOMPARE(control.scalarColorRange().dataMinimum, stats->minMagnitudeMm);
            QCOMPARE(control.scalarColorRange().dataMaximum, stats->maxMagnitudeMm);
            QVERIFY(mapper->GetScalarVisibility() && !mapper->GetScalarColorEnabled());
            auto *mesh = mapper->GetInput();
            QVERIFY(mesh);
            auto *scalars = mesh->GetPointData()->GetScalars();
            QVERIFY(scalars);
            QCOMPARE(size_t(mesh->GetNumberOfPoints()), geometry->vertexCount());
            QCOMPARE(scalars->GetNumberOfTuples(), mesh->GetNumberOfPoints());
            for (vtkIdType i = 0; i < mesh->GetNumberOfPoints(); ++i) {
                const auto &original = geometry->positionsMm[i];
                const double dz = original[0] / 200.0;
                QCOMPARE(flat[3 * i], 3.0);
                QCOMPARE(flat[3 * i + 1], 4.0);
                QCOMPARE(flat[3 * i + 2], dz);
                for (int axis = 0; axis < 3; ++axis)
                    QCOMPARE(mesh->GetPoint(i)[axis], original[axis] + scale * flat[3 * i + axis]);
                QCOMPARE(scalars->GetTuple1(i), std::hypot(3.0, 4.0, dz));
            }
            const auto pixels = inspectFrame(window);
            QVERIFY(pixels.lit > 50);
            QVERIFY2(pixels.red > 10 && pixels.blue > 10, "Missing one or both ends of the LUT");
        }
        QCOMPARE(activeChanges.count(), 1);
        QCOMPARE(errors.count(), 0);
    }

    void configPersistenceAndAccelerationThresholdGating() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString cfgPath = tempDir.filePath(QStringLiteral("parameters.ini"));
        qputenv("FOSD_CONFIG_FILE", cfgPath.toUtf8());

        config::ParameterStore store;
        VisualizationRuntimeSettings settings;
        QString error;
        QVERIFY(store.initialize(&settings, &error));
        QCOMPARE(settings.accelerationMode, QStringLiteral("auto"));
        QCOMPARE(settings.gpuMinVertexThreshold, 5000);

        // Write valid settings and verify round-trip
        settings.refreshIntervalMs = 25;
        settings.accelerationMode = QStringLiteral("gpu");
        settings.gpuMinVertexThreshold = 1234;
        QVERIFY(store.write(settings, true, &error));

        VisualizationRuntimeSettings reloaded;
        QVERIFY(store.initialize(&reloaded, &error));
        QCOMPARE(reloaded.refreshIntervalMs, 25);
        QCOMPARE(reloaded.accelerationMode, QStringLiteral("gpu"));
        QCOMPARE(reloaded.gpuMinVertexThreshold, 1234);

        // Invalid values must be rejected
        VisualizationRuntimeSettings badMode = reloaded;
        badMode.accelerationMode = QStringLiteral("cuda");
        QVERIFY(!store.write(badMode, true, &error));

        VisualizationRuntimeSettings badThresh = reloaded;
        badThresh.gpuMinVertexThreshold = -1;
        QVERIFY(!store.write(badThresh, true, &error));

        // Write a tiny valid STL so VisualizationControl has a real loaded model for threshold gating.
        const auto tiny = makeDeformablePlane(4, 3); // 12 vertices
        const QString stlPath = tempDir.filePath(QStringLiteral("tiny.stl"));
        vtkNew<vtkSTLWriter> writer;
        writer->SetFileName(stlPath.toLocal8Bit().constData());
        writer->SetInputData(tiny.mesh);
        QVERIFY(writer->Write() == 1);

        // Verify VisualizationControl::setAccelerationMode preserves refreshIntervalMs & gates GPU.
        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        window->SetSize(64, 64);
        VisualizationControl control(nullptr, window);
        QVERIFY(control.attach(window));
        QVERIFY(control.loadModel(stlPath));

        control.setAccelerationMode(QStringLiteral("cpu"));
        QVERIFY(!control.isGpuDeformationActive());
        QVERIFY(control.accelerationStatusText().startsWith(QStringLiteral("CPU")));

        VisualizationRuntimeSettings afterSwitch;
        QVERIFY(store.initialize(&afterSwitch, &error));
        QCOMPARE(afterSwitch.accelerationMode, QStringLiteral("cpu"));
        QCOMPARE(afterSwitch.refreshIntervalMs, 25);

        control.setAccelerationMode(QStringLiteral("gpu"));
        QVERIFY(control.isGpuDeformationActive());
        QVERIFY(control.accelerationStatusText().startsWith(QStringLiteral("GPU")));

        // auto mode with 12 vertices (< 1234 threshold) disables GPU.
        control.setAccelerationMode(QStringLiteral("auto"));
        QVERIFY(!control.isGpuDeformationActive());

        // Lower threshold to 5 (12 >= 5) -> auto mode activates GPU.
        afterSwitch.accelerationMode = QStringLiteral("auto");
        afterSwitch.gpuMinVertexThreshold = 5;
        QVERIFY(store.write(afterSwitch, true, &error));
        VisualizationControl controlAutoOn(nullptr, window);
        QVERIFY(controlAutoOn.attach(window));
        QVERIFY(controlAutoOn.loadModel(stlPath));
        QVERIFY(controlAutoOn.isGpuDeformationActive());

        qunsetenv("FOSD_CONFIG_FILE");
    }
};

QTEST_MAIN(GpuInteractionTests)
#include "gpu_interaction_tests.moc"
