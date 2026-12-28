#include "DeformationRenderer.h"

#include <vtkActor.h>
#include <vtkDataArray.h>
#include <cmath>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPoints.h>

namespace fosd {
namespace visualization {
DeformationRenderer::DeformationRenderer() = default;
DeformationRenderer::~DeformationRenderer() = default;

void DeformationRenderer::setOriginalMesh(const vtkPolyData *mesh) {

    clear();
    if (!mesh)
        return;

    m_originalMesh = vtkSmartPointer<vtkPolyData>::New();
    m_originalMesh->DeepCopy(const_cast<vtkPolyData *>(mesh));
    m_displayMesh = vtkSmartPointer<vtkPolyData>::New();
    m_displayMesh->DeepCopy(m_originalMesh);

    m_mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    m_mapper->SetInputData(m_displayMesh);
    m_mapper->ScalarVisibilityOff();

    m_actor = vtkSmartPointer<vtkActor>::New();
    m_actor->SetMapper(m_mapper);
}

void DeformationRenderer::applyResult(const core::CalculationResultPtr &result) {
    m_result = result;

    if (!m_originalMesh)
        return;

    const vtkIdType pointCount = m_originalMesh->GetNumberOfPoints();
    const bool flat = result && result->flatDisplacementsMm.size() == size_t(pointCount) * 3;
    if (flat) {
        auto points = m_displayMesh->GetPoints();
        if (points && points->GetDataType() == VTK_DOUBLE) {
            auto *data = static_cast<double *>(points->GetData()->GetVoidPointer(0));
            for (vtkIdType id = 0; id < pointCount; ++id) {
                const auto *value = result->flatDisplacementsMm.data() + size_t(id) * 3;
                double *xyz = data + size_t(id) * 3;
                if (result->geometrySource == core::GeometrySource::SurfacePositions) {
                    xyz[0] = value[0]; xyz[1] = value[1]; xyz[2] = value[2];
                } else {
                    double original[3]; m_originalMesh->GetPoint(id, original);
                    xyz[0] = original[0] + m_scale * value[0];
                    xyz[1] = original[1] + m_scale * value[1];
                    xyz[2] = original[2] + m_scale * value[2];
                }
            }
            points->GetData()->Modified();
            m_displayMesh->Modified();
            return;
        }
    }

    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    points->SetNumberOfPoints(pointCount);

    for (vtkIdType id = 0; id < pointCount; ++id) {
        double xyz[3];
        m_originalMesh->GetPoint(id, xyz);
        if (result && result->geometrySource == core::GeometrySource::SurfacePositions) {
            const auto position = result->deformedModel.value(id);
            if (position.size() == 3)
                for (int axis = 0; axis < 3; ++axis)
                    xyz[axis] = position[axis];
        } else if (result) {
            const auto delta = result->displacementMap.value(id);
            if (delta.size() == 3)
                for (int axis = 0; axis < 3; ++axis)
                    xyz[axis] += m_scale * delta[axis];
        }
        points->SetPoint(id, xyz);
    }
    
    m_displayMesh->SetPoints(points);
    m_displayMesh->Modified();
}

void DeformationRenderer::setDeformationScale(double scale) {
    m_scale = scale;
    applyResult(m_result);
}

void DeformationRenderer::resetDeformation() {
    applyResult(core::CalculationResultPtr());
}

void DeformationRenderer::clear() {
    m_result.reset();
    m_actor = nullptr;
    m_mapper = nullptr;
    m_displayMesh = nullptr;
    m_originalMesh = nullptr;
}

vtkPolyData *DeformationRenderer::displayMesh() const {
    return m_displayMesh;
}

vtkPolyDataMapper *DeformationRenderer::mapper() const {
    return m_mapper;
}

vtkActor *DeformationRenderer::actor() const {
    return m_actor;
}

} // namespace visualization
} // namespace fosd
