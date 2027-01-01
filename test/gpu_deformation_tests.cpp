#include "visualization/render/DeformationRenderer.h"
#include "visualization/render/GpuCapabilityProbe.h"
#include <QtTest>
#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkWindowToImageFilter.h>
#include <vtkImageData.h>
#include <vtkPointData.h>
#include <vtkDataArray.h>
#include <algorithm>
#include <cmath>

using namespace fosd;
using namespace fosd::visualization;

namespace {
vtkSmartPointer<vtkPolyData> mesh() {
    vtkNew<vtkPoints> points;
    points->InsertNextPoint(0., 0., 0.);
    points->InsertNextPoint(10., 0., 0.);
    points->InsertNextPoint(0., 10., 0.);
    auto output = vtkSmartPointer<vtkPolyData>::New();
    output->SetPoints(points);
    vtkNew<vtkCellArray> cells;
    vtkIdType ids[] = {0, 1, 2};
    cells->InsertNextCell(3, ids);
    output->SetPolys(cells);
    return output;
}
core::CalculationResultPtr deferredResult(double offsetZ = 0.0) {
    auto compiled = std::make_shared<core::CompiledDeformationModel>();
    compiled->algorithmId = QStringLiteral("HYYIFE");
    compiled->modelRevision = 1;
    compiled->dofCount = 1;
    compiled->vertexCount = 3;
    compiled->pointIds = {0, 1, 2};
    compiled->spans = {{0, 1}, {1, 1}, {2, 1}};
    compiled->entries = {{0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    compiled->constOffset = {{0, 0, 0}, {0, 0, 0}, {0, 0, offsetZ}};
    compiled->maxRowWeightL1 = 1.0;
    compiled->maxConstOffset = std::abs(offsetZ);
    core::CalculationResult result;
    result.modelRevision = 1;
    result.revision = 1;
    result.compiledModel = compiled;
    result.nodeDofs = {2.0};
    result.gpuDeferredPoints = true;
    return std::make_shared<const core::CalculationResult>(result);
}

std::vector<unsigned char> capture(vtkRenderWindow *window) {
    vtkNew<vtkWindowToImageFilter> filter;
    filter->SetInput(window);
    filter->ReadFrontBufferOff();
    filter->Update();
    auto *scalars = filter->GetOutput()->GetPointData()->GetScalars();
    if (!scalars)
        return {};
    const auto n = size_t(scalars->GetNumberOfTuples()) * size_t(scalars->GetNumberOfComponents());
    const auto *bytes = static_cast<const unsigned char *>(scalars->GetVoidPointer(0));
    return std::vector<unsigned char>(bytes, bytes + n);
}
}

class GpuDeformationTests final : public QObject {
    Q_OBJECT
private slots:
    void capabilityProbeAndForcedCpu() {
        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        vtkNew<vtkRenderer> probeRenderer;
        window->AddRenderer(probeRenderer);
        window->SetSize(32, 32);
        window->Render();
        qputenv("FOSD_FORCE_GPU_TIER", "cpu");
        const auto forced = GpuCapabilityProbe::probe(window);
        QCOMPARE(forced.tier, GpuAccelerationTier::CpuFallback);
        QVERIFY(forced.fallbackReason.contains(QStringLiteral("Forced")));
        qunsetenv("FOSD_FORCE_GPU_TIER");
        const auto detected = GpuCapabilityProbe::probe(window);
        QVERIFY(detected.glMajor >= 0);
    }

    void deferredResultFallsBackWithoutGpu() {
        DeformationRenderer renderer;
        renderer.setOriginalMesh(mesh());
        renderer.applyResult(deferredResult());
        QVERIFY(renderer.displayMesh());
        QCOMPARE(renderer.displayMesh()->GetPoint(0)[0], 2.0);
        QVERIFY(!renderer.isGpuDeformationActive());
    }

    void scaleAndRepeatedResourceUse() {
        DeformationRenderer renderer;
        renderer.setOriginalMesh(mesh());
        auto result = deferredResult();
        for (int i = 0; i < 20; ++i) {
            renderer.applyResult(result);
            renderer.setDeformationScale(0.5 + 0.1 * i);
            QVERIFY(std::isfinite(renderer.displayMesh()->GetPoint(0)[0]));
        }
    }

    void forcedShaderFailureDegrades() {
        qputenv("FOSD_FORCE_SHADER_FAIL", "1");
        DeformationRenderer renderer;
        renderer.setOriginalMesh(mesh());
        renderer.setGpuPreferred(true);
        renderer.applyResult(deferredResult());
        QVERIFY(!renderer.isGpuDeformationActive());
        QVERIFY(renderer.displayMesh());
        qunsetenv("FOSD_FORCE_SHADER_FAIL");
    }

    void gpuDeferredRenderPath() {
        qunsetenv("FOSD_FORCE_GPU_TIER");
        qunsetenv("FOSD_FORCE_SHADER_FAIL");
        DeformationRenderer renderer;
        renderer.setOriginalMesh(mesh());
        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        window->SetSize(64, 64);
        vtkNew<vtkRenderer> view;
        view->AddActor(renderer.actor());
        window->AddRenderer(view);
        window->Render();
        renderer.probeGpuCapabilities(window);
        renderer.setGpuPreferred(true);
        renderer.applyResult(deferredResult());
        window->Render();
        qInfo() << "GPU active after render" << renderer.isGpuDeformationActive();
        QVERIFY(renderer.gpuCapabilities().tier != GpuAccelerationTier::CpuFallback);
        QVERIFY(renderer.isGpuDeformationActive());
        QVERIFY(renderer.displayMesh()->GetPoint(0)[0] == 0.0);
        renderer.setDeformationScale(5.0);
        window->Render();
        QVERIFY(renderer.displayMesh()->GetPoint(0)[0] == 0.0);
        renderer.resetDeformation();
        QCOMPARE(renderer.displayMesh()->GetPoint(0)[0], 0.0);
    }

    void gpuCpuImageConsistency() {
        auto render = [](bool gpu) {
            DeformationRenderer renderer;
            renderer.setOriginalMesh(mesh());
            vtkNew<vtkRenderWindow> window;
            window->OffScreenRenderingOn();
            window->SetSize(96, 96);
            vtkNew<vtkRenderer> view;
            view->AddActor(renderer.actor());
            window->AddRenderer(view);
            window->Render();
            if (gpu) {
                renderer.probeGpuCapabilities(window);
                renderer.setGpuPreferred(true);
            } else {
                qputenv("FOSD_FORCE_GPU_TIER", "cpu");
                renderer.probeGpuCapabilities(window);
                renderer.setGpuPreferred(true);
                qunsetenv("FOSD_FORCE_GPU_TIER");
            }
            renderer.applyResult(deferredResult());
            window->Render();
            return std::make_pair(capture(window), renderer.displayMesh()->GetPoint(0)[0]);
        };
        auto renderUndeformed = []() {
            DeformationRenderer renderer;
            renderer.setOriginalMesh(mesh());
            vtkNew<vtkRenderWindow> window;
            window->OffScreenRenderingOn();
            window->SetSize(96, 96);
            vtkNew<vtkRenderer> view;
            view->AddActor(renderer.actor());
            window->AddRenderer(view);
            window->Render();
            return capture(window);
        };
        const auto undeformed = renderUndeformed();
        const auto gpu = render(true);
        const auto cpu = render(false);
        QVERIFY(!gpu.first.empty());
        QVERIFY(gpu.second == 0.0);
        QVERIFY(cpu.second == 2.0);
        QVERIFY(gpu.first.size() == cpu.first.size());
        size_t diffFromUndeformed = 0;
        for (size_t i = 0; i < gpu.first.size(); ++i) {
            if (std::abs(int(gpu.first[i]) - int(undeformed[i])) > 2)
                ++diffFromUndeformed;
        }
        qInfo() << "GPU deformed vs undeformed changed channels:" << diffFromUndeformed;
        QVERIFY2(diffFromUndeformed > 10, "GPU deformation did not visually move the rendered mesh");
        unsigned int maxDiff = 0;
        double sumSq = 0.0;
        for (size_t i = 0; i < gpu.first.size(); ++i) {
            const int d = int(gpu.first[i]) - int(cpu.first[i]);
            maxDiff = std::max(maxDiff, unsigned(std::abs(d)));
            sumSq += double(d * d);
        }
        const double rms = std::sqrt(sumSq / double(gpu.first.size()));
        const double psnr = rms > 0.0 ? 20.0 * std::log10(255.0 / rms) : 99.0;
        qInfo() << "GPU/CPU PSNR" << psnr << "max pixel diff" << maxDiff;
        QVERIFY(maxDiff < 8u);
        QVERIFY(psnr > 30.0);
    }

    void deferredDisplacementWithConstantOffset() {
        DeformationRenderer renderer;
        renderer.setOriginalMesh(mesh());
        vtkNew<vtkRenderWindow> window;
        window->OffScreenRenderingOn();
        window->SetSize(64, 64);
        vtkNew<vtkRenderer> view;
        view->AddActor(renderer.actor());
        window->AddRenderer(view);
        window->Render();
        renderer.probeGpuCapabilities(window);
        renderer.setGpuPreferred(true);
        const auto result = deferredResult(3.0);
        renderer.applyResult(result);
        window->Render();
        QVERIFY(renderer.gpuCapabilities().tier != GpuAccelerationTier::CpuFallback);
        QVERIFY(renderer.isGpuDeformationActive());
        QVERIFY(renderer.displayMesh()->GetPoint(2)[2] == 0.0);
        renderer.setGpuPreferred(false);
        renderer.applyResult(result);
        QCOMPARE(renderer.displayMesh()->GetPoint(2)[2], 5.0);
    }
};

QTEST_MAIN(GpuDeformationTests)
#include "gpu_deformation_tests.moc"
