#include "DeformationRenderer.h"
#include "DeformationPolyDataMapper.h"

#include <vtkActor.h>
#include <vtkRenderWindow.h>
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
    auto doublePoints = vtkSmartPointer<vtkPoints>::New();
    doublePoints->SetDataTypeToDouble();
    doublePoints->SetNumberOfPoints(m_originalMesh->GetNumberOfPoints());
    for (vtkIdType id = 0; id < m_originalMesh->GetNumberOfPoints(); ++id) {
        double xyz[3];
        m_originalMesh->GetPoint(id, xyz);
        doublePoints->SetPoint(id, xyz);
    }
    m_displayMesh->SetPoints(doublePoints);

    m_mapper = vtkSmartPointer<DeformationPolyDataMapper>::New();
    m_mapper->SetInputData(m_displayMesh);
    m_mapper->ScalarVisibilityOff();
    const bool active = m_gpuPreferred &&
                        m_gpuCapabilities.tier != GpuAccelerationTier::CpuFallback &&
                        !m_gpuCapabilities.isSoftwareRenderer;
    m_mapper->SetGpuEnabled(active);

    m_actor = vtkSmartPointer<vtkActor>::New();
    m_actor->SetMapper(m_mapper);
}

void DeformationRenderer::applyResult(const core::CalculationResultPtr &input) {
    core::CalculationResultPtr result = input;
    if (input && input->gpuDeferredPoints && input->compiledModel && !isGpuDeformationActive()) {
        std::vector<double> flat;
        const std::vector<double> dofs(input->nodeDofs.cbegin(), input->nodeDofs.cend());
        if (input->compiledModel->evaluateAllMm(dofs.data(), dofs.size(), flat)) {
            auto cpu = std::make_shared<core::CalculationResult>(*input);
            cpu->flatDisplacementsMm = std::move(flat);
            cpu->gpuDeferredPoints = false;
            result = std::make_shared<const core::CalculationResult>(std::move(*cpu));
        }
    }
    m_result = result;

    if (!m_originalMesh)
        return;

    if (result && result->gpuDeferredPoints && result->compiledModel && isGpuDeformationActive()) {
        m_mapper->SetCompiledModel(result->compiledModel);
        m_mapper->AttachPointAttributes(m_displayMesh);
        m_mapper->SetDofs(result->nodeDofs);
        m_mapper->SetDeformationScale(m_scale);
        m_mapper->SetGeometryMode(result->geometrySource);
        const std::vector<double> dofs(result->nodeDofs.cbegin(), result->nodeDofs.cend());
        const double maxDispMm =
            result->compiledModel->estimateMaxDisplacementBoundMm(dofs.data(), dofs.size());
        m_mapper->SetBoundsPadding(maxDispMm * std::max(1.0, std::abs(m_scale)));
        return;
    }

    const vtkIdType pointCount = m_originalMesh->GetNumberOfPoints();
    if (m_mapper)
        m_mapper->SetBoundsPadding(0.0);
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
    if (isGpuDeformationActive() && m_result && m_result->gpuDeferredPoints && m_result->compiledModel) {
        m_mapper->SetDeformationScale(scale);
        const std::vector<double> dofs(m_result->nodeDofs.cbegin(), m_result->nodeDofs.cend());
        const double maxDispMm =
            m_result->compiledModel->estimateMaxDisplacementBoundMm(dofs.data(), dofs.size());
        m_mapper->SetBoundsPadding(maxDispMm * std::max(1.0, std::abs(m_scale)));
        return;
    }
    applyResult(m_result);
}

void DeformationRenderer::probeGpuCapabilities(vtkRenderWindow *window) {
    m_gpuCapabilities = GpuCapabilityProbe::probe(window);
    const bool active = m_gpuPreferred &&
        m_gpuCapabilities.tier != GpuAccelerationTier::CpuFallback &&
        !m_gpuCapabilities.isSoftwareRenderer;
    if (m_mapper)
        m_mapper->SetGpuEnabled(active);
}

void DeformationRenderer::setGpuPreferred(bool preferred) {
    m_gpuPreferred = preferred;
    if (m_mapper) {
        const bool active = preferred && m_gpuCapabilities.tier != GpuAccelerationTier::CpuFallback &&
            !m_gpuCapabilities.isSoftwareRenderer;
        m_mapper->SetGpuEnabled(active);
    }
}

bool DeformationRenderer::isGpuDeformationActive() const {
    return m_mapper && m_mapper->GetGpuEnabled() && !m_mapper->GetShaderFaulted();
}

void DeformationRenderer::resetDeformation() {
    if (m_mapper)
        m_mapper->SetDeformationMode(0);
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
