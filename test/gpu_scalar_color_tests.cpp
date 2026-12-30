#include "calculation/fbg/HYYIFE.h"
#include "visualization/render/DeformationPolyDataMapper.h"
#include "visualization/render/DeformationRenderer.h"
#include "visualization/render/GpuCapabilityProbe.h"
#include "visualization/render/GpuScalarReducer.h"
#include "visualization/render/ScalarColorMapper.h"
#include <QtTest>
#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkWindowToImageFilter.h>
#include <algorithm>
#include <cmath>
#include <vector>

using namespace fosd;
using namespace fosd::Calculation;
using namespace fosd::visualization;

namespace {
struct GridFixture {
    vtkSmartPointer<vtkPolyData> mesh;
    core::ModelData modelData;
};

GridFixture makeGridMesh(int nx, int ny, double xMin, double xMax, double yMin, double yMax, double z0 = 0.0) {
    GridFixture out;
    vtkNew<vtkPoints> pts;
    vtkNew<vtkCellArray> cells;
    for (int j = 0; j < ny; ++j) {
        const double y = yMin + (yMax - yMin) * double(j) / double(std::max(1, ny - 1));
        for (int i = 0; i < nx; ++i) {
            const double x = xMin + (xMax - xMin) * double(i) / double(std::max(1, nx - 1));
            const vtkIdType id = pts->InsertNextPoint(x, y, z0);
            out.modelData.insert(core::PointId(id), {x, y, z0});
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
    out.mesh = vtkSmartPointer<vtkPolyData>::New();
    out.mesh->SetPoints(pts);
    out.mesh->SetPolys(cells);
    return out;
}

std::shared_ptr<core::CompiledDeformationModel> makeSyntheticModel(size_t n) {
    auto m = std::make_shared<core::CompiledDeformationModel>();
    m->algorithmId = QStringLiteral("Synthetic.Linear");
    m->modelRevision = 1;
    m->configurationRevision = 1;
    m->dofCount = 2;
    m->vertexCount = uint32_t(n);
    m->pointIds.resize(n);
    m->spans.resize(n);
    m->constOffset.resize(n);
    m->entries.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        m->pointIds[i] = core::PointId(i);
        m->spans[i] = {uint32_t(i * 2), 2};
        m->constOffset[i] = {0.0, 0.0, 0.0};
        const double vx = double(int(i % 17) - 8);
        const double vy = double(int((i / 17) % 13) - 6) * 0.5;
        const double vz = double(int((i / 7) % 21) - 10) * 1.25;
        m->entries.push_back({0, vx, vy, 0.0});
        m->entries.push_back({1, 0.0, 0.0, vz});
    }
    return m;
}

std::vector<unsigned char> captureRgb(vtkRenderWindow *window) {
    vtkNew<vtkWindowToImageFilter> filter;
    filter->SetInput(window);
    filter->ReadFrontBufferOff();
    filter->Update();
    auto *scalars = filter->GetOutput()->GetPointData()->GetScalars();
    if (!scalars)
        return {};
    const size_t n = size_t(scalars->GetNumberOfTuples()) * size_t(scalars->GetNumberOfComponents());
    const auto *bytes = static_cast<const unsigned char *>(scalars->GetVoidPointer(0));
    return std::vector<unsigned char>(bytes, bytes + n);
}

struct ImageMetrics {
    double psnr = 0.0;
    unsigned int maxDiff = 0;
    size_t changedPixels = 0;
};

ImageMetrics compareImages(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b) {
    ImageMetrics m;
    if (a.empty() || a.size() != b.size())
        return m;
    double sumSq = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        const unsigned int d = unsigned(std::abs(int(a[i]) - int(b[i])));
        m.maxDiff = std::max(m.maxDiff, d);
        sumSq += double(d * d);
        if (d > 2)
            ++m.changedPixels;
    }
    const double rms = std::sqrt(sumSq / double(a.size()));
    m.psnr = rms > 0.0 ? 20.0 * std::log10(255.0 / rms) : 99.0;
    return m;
}

core::CalculationResultPtr buildHyyResult(const GridFixture &grid, const NodeDofs &dofs,
                                          bool deferred, quint64 rev = 1) {
    HYYIFE alg;
    auto compiled = alg.compileModelWeights(grid.modelData, 1, 1);
    auto r = std::make_shared<core::CalculationResult>();
    r->algorithmId = alg.IFEId();
    r->modelRevision = 1;
    r->configurationRevision = 1;
    r->revision = rev;
    r->nodeDofs = QVector<double>(dofs.cbegin(), dofs.cend());
    r->compiledModel = compiled;
    r->gpuDeferredPoints = deferred;
    if (!deferred) {
        std::vector<double> flat;
        compiled->evaluateAllMm(dofs.data(), dofs.size(), flat, false);
        r->flatDisplacementsMm = flat;
        for (uint32_t i = 0; i < compiled->vertexCount; ++i) {
            const double dx = flat[size_t(i) * 3];
            const double dy = flat[size_t(i) * 3 + 1];
            const double dz = flat[size_t(i) * 3 + 2];
            r->displacementMap.insert(core::PointId(i), {dx, dy, dz});
            const auto orig = grid.modelData.value(core::PointId(i));
            r->deformedModel.insert(core::PointId(i), {orig[0] + dx, orig[1] + dy, orig[2] + dz});
        }
    }
    return r;
}
} // namespace

class GpuScalarColorTests final : public QObject {
    Q_OBJECT
private slots:
    void computeShader10kAccuracyAllFieldsAndModes() {
        qunsetenv("FOSD_FORCE_GPU_TIER");
        qunsetenv("FOSD_FORCE_SHADER_FAIL");

        auto m = makeSyntheticModel(10000);
        const QVector<double> dofs{1.0, 1.5};

        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        window->SetSize(32, 32);
        vtkNew<vtkRenderer> view;
        window->AddRenderer(view);
        window->Render();
        const auto caps = GpuCapabilityProbe::probe(window);
        QVERIFY(caps.tier != GpuAccelerationTier::CpuFallback);

        GpuScalarReducer reducer;
        const std::vector<std::pair<ScalarField, ScalarValueMode>> cases = {
            {ScalarField::DisplacementX, ScalarValueMode::Signed},
            {ScalarField::DisplacementY, ScalarValueMode::Signed},
            {ScalarField::DisplacementZ, ScalarValueMode::Signed},
            {ScalarField::Magnitude, ScalarValueMode::Signed},
            {ScalarField::DisplacementX, ScalarValueMode::Absolute},
            {ScalarField::DisplacementZ, ScalarValueMode::Absolute},
            {ScalarField::Magnitude, ScalarValueMode::Absolute},
        };

        for (const auto &[field, vmode] : cases) {
            double cpuLo = 0, cpuHi = 0, gpuLo = 0, gpuHi = 0;
            QString err;
            QVERIFY(GpuScalarReducer::reduce(*m, dofs, field, vmode, cpuLo, cpuHi, &err));
            QVERIFY(reducer.reduce(*m, dofs, field, vmode, window, caps.tier, gpuLo, gpuHi, &err));
            if (caps.tier == GpuAccelerationTier::Gl43Compute)
                QVERIFY(reducer.lastReductionUsedGpuCompute());
            const double errLo = std::abs(gpuLo - cpuLo);
            const double errHi = std::abs(gpuHi - cpuHi);
            qInfo() << "10k Compute reduction field" << int(field) << "vmode" << int(vmode)
                    << "cpu=[" << cpuLo << "," << cpuHi << "] gpu=[" << gpuLo << "," << gpuHi
                    << "] errLo=" << errLo << "errHi=" << errHi;
            QVERIFY2(errLo <= 1e-4, qPrintable(QString("min error %1").arg(errLo)));
            QVERIFY2(errHi <= 1e-4, qPrintable(QString("max error %1").arg(errHi)));
        }

        // Constant zero field
        const QVector<double> zeroDofs{0.0, 0.0};
        double zLo = 1, zHi = 1;
        QString err;
        QVERIFY(reducer.reduce(*m, zeroDofs, ScalarField::Magnitude, ScalarValueMode::Signed,
                               window, caps.tier, zLo, zHi, &err));
        QCOMPARE(zLo, 0.0);
        QCOMPARE(zHi, 0.0);

        // SurfacePositions generic reducer check with non-zero original Z
        const auto surfGrid = makeGridMesh(20, 10, 50.0, 850.0, 110.0, 510.0, 5.0);
        auto surfCompiled = std::make_shared<core::CompiledDeformationModel>();
        surfCompiled->algorithmId = QStringLiteral("Test.Surface");
        surfCompiled->modelRevision = 2;
        surfCompiled->configurationRevision = 2;
        surfCompiled->geometrySource = core::GeometrySource::SurfacePositions;
        surfCompiled->dofCount = 2;
        surfCompiled->vertexCount = uint32_t(surfGrid.modelData.size());
        for (uint32_t i = 0; i < surfCompiled->vertexCount; ++i) {
            const auto p = surfGrid.modelData.value(core::PointId(i));
            const uint32_t base = uint32_t(surfCompiled->entries.size());
            surfCompiled->pointIds.push_back(core::PointId(i));
            surfCompiled->constOffset.push_back({{p[0], p[1], 0.0}});
            surfCompiled->entries.push_back({0, 0.0, 0.0, 1.0});
            surfCompiled->entries.push_back({1, 0.0, 0.0, (p[0] - 50.0) / 800.0});
            surfCompiled->spans.push_back({base, 2});
        }
        QVector<double> surfDofs{10.0, 25.0};
        double sCpuLo = 0, sCpuHi = 0, sGpuLo = 0, sGpuHi = 0;
        QVERIFY(GpuScalarReducer::reduce(*surfCompiled, surfDofs, ScalarField::DisplacementZ,
                                         ScalarValueMode::Signed, sCpuLo, sCpuHi, &err,
                                         surfGrid.mesh));
        QVERIFY(reducer.reduce(*surfCompiled, surfDofs, ScalarField::DisplacementZ,
                               ScalarValueMode::Signed, window, caps.tier, sGpuLo, sGpuHi, &err,
                               surfGrid.mesh));
        if (caps.tier == GpuAccelerationTier::Gl43Compute)
            QVERIFY(reducer.lastReductionUsedGpuCompute());
        QVERIFY(std::abs(sGpuLo - sCpuLo) <= 1e-4);
        QVERIFY(std::abs(sGpuHi - sCpuHi) <= 1e-4);

        // GL 3.3 fallback check
        double gl33Lo = 0, gl33Hi = 0;
        QVERIFY(reducer.reduce(*m, dofs, ScalarField::Magnitude, ScalarValueMode::Absolute,
                               window, GpuAccelerationTier::Gl33Shader, gl33Lo, gl33Hi, &err));
        QVERIFY(!reducer.lastReductionUsedGpuCompute());
        double refLo = 0, refHi = 0;
        QVERIFY(GpuScalarReducer::reduce(*m, dofs, ScalarField::Magnitude, ScalarValueMode::Absolute,
                                         refLo, refHi, &err));
        QVERIFY(std::abs(gl33Lo - refLo) <= 1e-11);
        QVERIFY(std::abs(gl33Hi - refHi) <= 1e-11);

        reducer.ReleaseGraphicsResources(window);
    }

    void lutThreeModesPsnrAndClear() {
        qunsetenv("FOSD_FORCE_GPU_TIER");
        qunsetenv("FOSD_FORCE_SHADER_FAIL");

        const auto grid = makeGridMesh(20, 10, 0.0, 1400.0, -150.0, 150.0, 0.0);
        HYYIFE alg;
        const NodeDofs dofs = alg.calculateDofs(Strain(12, 8e-4));
        const auto gpuRes = buildHyyResult(grid, dofs, true, 1);
        const auto cpuRes = buildHyyResult(grid, dofs, false, 1);

        auto renderScene = [&](bool useGpu, const ScalarColorSettings &settings,
                               std::vector<unsigned char> &outImg,
                               bool *usedComputeOut = nullptr) {
            DeformationRenderer defRenderer;
            defRenderer.setOriginalMesh(grid.mesh);
            vtkNew<vtkRenderWindow> window;
            window->OffScreenRenderingOn();
            window->SetSize(256, 160);
            vtkNew<vtkRenderer> view;
            view->SetBackground(0.05, 0.05, 0.08);
            view->AddActor(defRenderer.actor());
            window->AddRenderer(view);

            auto *cam = view->GetActiveCamera();
            cam->SetPosition(700.0, -900.0, 1200.0);
            cam->SetFocalPoint(700.0, 0.0, 0.0);
            cam->SetViewUp(0.0, 0.0, 1.0);
            view->ResetCameraClippingRange();
            window->Render();

            if (useGpu) {
                defRenderer.probeGpuCapabilities(window);
                defRenderer.setGpuPreferred(true);
            } else {
                qputenv("FOSD_FORCE_GPU_TIER", "cpu");
                defRenderer.probeGpuCapabilities(window);
                defRenderer.setGpuPreferred(false);
                qunsetenv("FOSD_FORCE_GPU_TIER");
            }

            defRenderer.setDeformationScale(10.0);
            defRenderer.applyResult(useGpu ? gpuRes : cpuRes);

            ScalarColorMapper colorMapper;
            QString err;
            QVERIFY(colorMapper.setSettings(settings, &err));
            if (settings.enabled) {
                if (useGpu) {
                    auto *dm = dynamic_cast<DeformationPolyDataMapper *>(defRenderer.mapper());
                    QVERIFY(dm);
                    QVERIFY(colorMapper.applyGpuResult(
                        gpuRes, defRenderer.displayMesh(), dm, window,
                        defRenderer.gpuCapabilities().tier, &err));
                    if (usedComputeOut)
                        *usedComputeOut = colorMapper.lastReductionUsedGpuCompute();
                } else {
                    QVERIFY(colorMapper.applyResult(cpuRes, defRenderer.displayMesh(),
                                                    defRenderer.mapper(), &err));
                }
            }
            view->ResetCameraClippingRange();
            window->Render();
            outImg = captureRgb(window);
        };

        ScalarColorSettings uncoloredSettings;
        uncoloredSettings.enabled = false;
        std::vector<unsigned char> gpuUncolored, cpuUncolored, gpuZero;
        renderScene(true, uncoloredSettings, gpuUncolored);
        renderScene(false, uncoloredSettings, cpuUncolored);
        // Check if GPU moved at all relative to zero-DOF undeformed mesh!
        auto zeroRes = buildHyyResult(grid, NodeDofs(20, 0.0), true, 2);
        {
            DeformationRenderer def0; def0.setOriginalMesh(grid.mesh);
            vtkNew<vtkRenderWindow> w0; w0->OffScreenRenderingOn(); w0->SetSize(256, 160);
            vtkNew<vtkRenderer> v0; v0->SetBackground(0.05, 0.05, 0.08); v0->AddActor(def0.actor()); w0->AddRenderer(v0);
            auto *cam = v0->GetActiveCamera(); cam->SetPosition(700.0, -900.0, 1200.0); cam->SetFocalPoint(700.0, 0.0, 0.0); cam->SetViewUp(0.0, 0.0, 1.0);
            v0->ResetCameraClippingRange(); w0->Render();
            gpuZero = captureRgb(w0);
        }
        const auto gpuVsZero = compareImages(gpuUncolored, gpuZero);
        const auto cpuVsZero = compareImages(cpuUncolored, gpuZero);
        const auto uncoloredMatch = compareImages(gpuUncolored, cpuUncolored);
        qInfo() << "Uncolored 20x10 HYY gpuVsZero changed=" << gpuVsZero.changedPixels
                << "cpuVsZero changed=" << cpuVsZero.changedPixels
                << "gpuVsCpu PSNR=" << uncoloredMatch.psnr << "dB maxPixelDiff="
                << uncoloredMatch.maxDiff;
        QVERIFY2(gpuVsZero.changedPixels > 50, "Uncolored GPU mesh did not deform");
        QVERIFY2(uncoloredMatch.psnr > 40.0,
                 qPrintable(QString("Uncolored GPU/CPU PSNR too low: %1").arg(uncoloredMatch.psnr)));

        struct ModeCase {
            const char *name;
            ScalarMappingMode mapping;
            ColorRangeMode range;
            bool expectCompute;
        };
        const ModeCase modes[] = {
            {"Normalized", ScalarMappingMode::Normalized, ColorRangeMode::Automatic, true},
            {"Physical+Automatic", ScalarMappingMode::Physical, ColorRangeMode::Automatic, true},
            {"Physical+Manual", ScalarMappingMode::Physical, ColorRangeMode::Manual, false},
        };

        for (const auto &mc : modes) {
            ScalarColorSettings s;
            s.enabled = true;
            s.field = ScalarField::Magnitude;
            s.mappingMode = mc.mapping;
            s.rangeMode = mc.range;
            s.valueMode = ScalarValueMode::Signed;
            s.minimum = 0.0;
            s.maximum = 10.0;
            bool usedCompute = false;
            std::vector<unsigned char> gpuImg;
            std::vector<unsigned char> cpuImg;
            renderScene(true, s, gpuImg, &usedCompute);
            renderScene(false, s, cpuImg);

            // Prove Manual+Physical skips compute reduction; Auto/Normalized runs it.
            QCOMPARE(usedCompute, mc.expectCompute);

            // Prove GPU LUT shader actually painted colors different from uncolored mesh.
            const auto vsUncolored = compareImages(gpuImg, gpuUncolored);
            QVERIFY2(vsUncolored.changedPixels > 50,
                     qPrintable(QString("%1 GPU LUT did not change pixels").arg(mc.name)));

            // Compare GPU LUT image against CPU ScalarColorMapper reference.
            const auto vsCpu = compareImages(gpuImg, cpuImg);
            qInfo() << "LUT mode" << mc.name << "PSNR=" << vsCpu.psnr
                    << "dB maxPixelDiff=" << vsCpu.maxDiff
                    << "changedVsUncolored=" << vsUncolored.changedPixels;
            QVERIFY2(vsCpu.psnr > 35.0,
                     qPrintable(QString("%1 PSNR too low: %2").arg(mc.name).arg(vsCpu.psnr)));
        }

        // Verify ScalarColorMapper::clear disables GPU LUT coloring cleanly.
        {
            DeformationRenderer defRenderer;
            defRenderer.setOriginalMesh(grid.mesh);
            vtkNew<vtkRenderWindow> window;
            window->OffScreenRenderingOn();
            window->SetSize(256, 160);
            vtkNew<vtkRenderer> view;
            view->SetBackground(0.05, 0.05, 0.08);
            view->AddActor(defRenderer.actor());
            window->AddRenderer(view);
            auto *cam = view->GetActiveCamera();
            cam->SetPosition(700.0, -900.0, 1200.0);
            cam->SetFocalPoint(700.0, 0.0, 0.0);
            cam->SetViewUp(0.0, 0.0, 1.0);
            view->ResetCameraClippingRange();
            window->Render();
            defRenderer.probeGpuCapabilities(window);
            defRenderer.setGpuPreferred(true);
            defRenderer.setDeformationScale(10.0);
            defRenderer.applyResult(gpuRes);

            ScalarColorMapper colorMapper;
            ScalarColorSettings s;
            s.enabled = true;
            s.field = ScalarField::Magnitude;
            s.mappingMode = ScalarMappingMode::Physical;
            s.rangeMode = ColorRangeMode::Automatic;
            QString err;
            QVERIFY(colorMapper.setSettings(s, &err));
            auto *dm = dynamic_cast<DeformationPolyDataMapper *>(defRenderer.mapper());
            QVERIFY(dm);
            QVERIFY(colorMapper.applyGpuResult(gpuRes, defRenderer.displayMesh(), dm, window,
                                               defRenderer.gpuCapabilities().tier, &err));
            QVERIFY(dm->GetScalarColorEnabled());
            colorMapper.clear(defRenderer.displayMesh(), dm);
            QVERIFY(!dm->GetScalarColorEnabled());
            view->ResetCameraClippingRange();
            window->Render();
            const auto clearedImg = captureRgb(window);
            const auto clearedVsUncolored = compareImages(clearedImg, gpuUncolored);
            qInfo() << "After clear vs uncolored PSNR=" << clearedVsUncolored.psnr
                    << "dB maxPixelDiff=" << clearedVsUncolored.maxDiff;
            QVERIFY(clearedVsUncolored.psnr > 45.0);
        }
    }
};

QTEST_MAIN(GpuScalarColorTests)
#include "gpu_scalar_color_tests.moc"
