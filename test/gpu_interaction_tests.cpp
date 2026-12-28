#include "visualization/render/DeformationRenderer.h"
#include "visualization/interaction/PointPicker.h"
#include "visualization/marker/KeyPointManager.h"
#include <QtTest>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>

using namespace fosd;
using namespace fosd::visualization;
namespace {
vtkSmartPointer<vtkPolyData> mesh() { vtkNew<vtkPoints> p; p->InsertNextPoint(0,0,0); p->InsertNextPoint(1,0,0); p->InsertNextPoint(0,1,0); auto m=vtkSmartPointer<vtkPolyData>::New(); m->SetPoints(p); return m; }
core::CalculationResultPtr result() { auto c=std::make_shared<core::CompiledDeformationModel>(); c->vertexCount=3; c->dofCount=1; c->pointIds={0,1,2}; c->spans={{0,1},{1,1},{2,1}}; c->entries={{0,1,0,0},{0,1,0,0},{0,1,0,0}}; c->constOffset={{{0,0,0},{0,0,0},{0,0,0}}}; core::CalculationResult r; r.compiledModel=c; r.nodeDofs={2}; r.gpuDeferredPoints=true; return std::make_shared<const core::CalculationResult>(r); }
}
class GpuInteractionTests final : public QObject { Q_OBJECT
private slots:
 void deferredSelectionAndBounds() {
    auto m=mesh(); DeformationRenderer renderer; renderer.setOriginalMesh(m); renderer.applyResult(result());
    KeyPointManager keys; auto model=std::make_shared<core::ModelData>(); (*model)[0]={0,0,0}; (*model)[1]={1,0,0}; (*model)[2]={0,1,0}; keys.setModel(model, renderer.displayMesh()); keys.setResult(result()); keys.setDeformationScale(10.0);
    PointPicker picker; picker.setKeyPointManager(&keys); picker.setMesh(renderer.displayMesh(), model, renderer.actor()); auto settings=PickingSettings(); settings.enabled=true; picker.setSettings(settings); picker.setResult(result()); picker.setDeformationScale(10.0); auto info=picker.selectPoint(0); QVERIFY(info.valid); QCOMPARE(info.displacementMm[0], 2.0); QCOMPARE(info.displayPositionMm[0], 20.0);
 }
};
QTEST_MAIN(GpuInteractionTests)
#include "gpu_interaction_tests.moc"
