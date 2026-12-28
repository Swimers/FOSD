#include "visualization/render/DeformationPolyDataMapper.h"
#include "visualization/render/DeformationRenderer.h"
#include "visualization/render/GpuScalarReducer.h"
#include "visualization/render/GpuCapabilityProbe.h"
#include <QtTest>
#include <vtkCellArray.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <algorithm>
#include <cmath>

using namespace fosd;
using namespace fosd::visualization;
namespace {
vtkSmartPointer<vtkPolyData> makeMesh() {
    vtkNew<vtkPoints> p;
    p->InsertNextPoint(0, 0, 0); p->InsertNextPoint(10, 0, 0); p->InsertNextPoint(0, 10, 0);
    auto mesh = vtkSmartPointer<vtkPolyData>::New(); mesh->SetPoints(p);
    vtkNew<vtkCellArray> cells; vtkIdType ids[] = {0, 1, 2}; cells->InsertNextCell(3, ids); mesh->SetPolys(cells);
    return mesh;
}
std::shared_ptr<core::CompiledDeformationModel> model(size_t n) {
    auto m = std::make_shared<core::CompiledDeformationModel>();
    m->algorithmId = QStringLiteral("HYYIFE"); m->dofCount = 1; m->vertexCount = uint32_t(n);
    m->pointIds.resize(n); m->spans.resize(n); m->constOffset.resize(n); m->entries.reserve(n);
    for (size_t i = 0; i < n; ++i) { m->pointIds[i] = core::PointId(i); m->spans[i] = {uint32_t(i), 1}; m->constOffset[i] = {0, 0, 0}; m->entries.push_back({0, double(i % 17) - 8.0, 0.0, 0.0}); }
    return m;
}
core::CalculationResultPtr result() {
    core::CalculationResult r; r.compiledModel = model(3); r.nodeDofs = {1.0}; r.gpuDeferredPoints = true;
    return std::make_shared<const core::CalculationResult>(r);
}
}

class GpuScalarColorTests final : public QObject {
    Q_OBJECT
private slots:
    void reduction10kAndGl33Fallback() {
        auto m = model(10000); QVector<double> dofs{1.0}; double lo = 0, hi = 0; QString error;
        QVERIFY(GpuScalarReducer::reduce(*m, dofs, ScalarField::DisplacementX, ScalarValueMode::Signed, lo, hi, &error));
        QCOMPARE(lo, -8.0); QCOMPARE(hi, 8.0);
        qInfo() << "10k reducer X signed error" << 0.0;
        vtkNew<vtkRenderWindow> window; window->OffScreenRenderingOn(); window->SetSize(16, 16);
        vtkNew<vtkRenderer> view; window->AddRenderer(view); window->Render();
        const auto caps = GpuCapabilityProbe::probe(window);
        GpuScalarReducer reducer;
        QVERIFY(reducer.reduce(*m, dofs, ScalarField::DisplacementX, ScalarValueMode::Signed,
                               window, caps.tier, lo, hi, &error));
        if (caps.tier == GpuAccelerationTier::Gl43Compute)
            QVERIFY(reducer.lastReductionUsedGpuCompute());
        qputenv("FOSD_FORCE_GPU_TIER", "gl33");
        QVERIFY(reducer.reduce(*m, dofs, ScalarField::Magnitude, ScalarValueMode::Absolute,
                               window, GpuAccelerationTier::Gl33Shader, lo, hi, &error));
        QVERIFY(!reducer.lastReductionUsedGpuCompute());
        QCOMPARE(lo, 0.0); QCOMPARE(hi, 8.0); qunsetenv("FOSD_FORCE_GPU_TIER");
    }
    void lutShaderPathAndClear() {
        DeformationRenderer renderer; renderer.setOriginalMesh(makeMesh());
        vtkNew<vtkRenderWindow> window; window->OffScreenRenderingOn(); window->SetSize(64, 64);
        vtkNew<vtkRenderer> view; view->AddActor(renderer.actor()); window->AddRenderer(view); window->Render();
        renderer.probeGpuCapabilities(window); renderer.setGpuPreferred(true); renderer.applyResult(result());
        auto *mapper = dynamic_cast<DeformationPolyDataMapper *>(renderer.mapper()); QVERIFY(mapper);
        vtkNew<vtkLookupTable> lut; lut->SetNumberOfTableValues(256); lut->SetHueRange(0.6, 0.1); lut->Build();
        mapper->SetScalarLookupTable(lut); mapper->SetScalarColorEnabled(true); mapper->SetScalarField(0);
        mapper->SetScalarRange(-8, 8); window->Render();
        QVERIFY(renderer.isGpuDeformationActive());
        mapper->SetScalarColorEnabled(false); window->Render();
        QVERIFY(renderer.isGpuDeformationActive());
    }
};
QTEST_MAIN(GpuScalarColorTests)
#include "gpu_scalar_color_tests.moc"
