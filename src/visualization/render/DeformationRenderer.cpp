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

void DeformationRenderer::applyResult(const core::CalculationResultPtr &result) {
    if (!m_originalMesh || !m_displayMesh || !m_mapper)
        return;
    const auto count = m_originalMesh->GetNumberOfPoints();
    auto *points = m_displayMesh->GetPoints();
    if (count <= 0 || !points || points->GetNumberOfPoints() != count ||
        points->GetDataType() != VTK_DOUBLE)
        return;

    const bool deferred = result && result->gpuDeferredPoints;
    if (deferred) {
        const auto &model = result->compiledModel;
        if (!model || model->vertexCount != size_t(count) ||
            model->dofCount != size_t(result->nodeDofs.size()) || result->nodeDofs.isEmpty())
            return;
        for (double value : result->nodeDofs)
            if (!std::isfinite(value))
                return;
        if (!isGpuDeformationActive() &&
            (model->spans.size() != size_t(count) || model->constOffset.size() != size_t(count)))
            return;
    } else if (result) {
        if (result->flatDisplacementsMm.size() != size_t(count) * 3)
            return;
        if (!result->statistics || !result->statistics->matchesResult(
                result->modelRevision, result->configurationRevision,
                result->revision, core::StatPrecision::Double)) {
            for (double value : result->flatDisplacementsMm)
                if (!std::isfinite(value))
                    return;
        }
    }

    auto *data = static_cast<double *>(points->GetData()->GetVoidPointer(0));
    auto restore = [&] {
        for (vtkIdType i = 0; i < count; ++i)
            m_originalMesh->GetPoint(i, data + 3 * i);
        points->Modified();
        m_displayMesh->Modified();
        m_cpuPointsModified = false;
    };
    if (deferred && isGpuDeformationActive() && result->nodeDofs.size() <= 64) {
        m_mapper->SetCompiledModel(result->compiledModel);
        m_mapper->AttachPointAttributes(m_displayMesh);
        if (!isGpuDeformationActive())
            return;
        if (m_cpuPointsModified)
            restore();
        m_mapper->SetDofs(result->nodeDofs);
        m_mapper->SetDeformationScale(m_scale);
        m_mapper->SetDeformationMode(1);
        const double bound = result->compiledModel->estimateMaxDisplacementBoundMm(
            result->nodeDofs.constData(), result->nodeDofs.size());
        const double pad = bound * std::max(1.0, std::abs(m_scale));
        m_mapper->SetBoundsPadding(std::isfinite(pad) ? pad : 0.0);
        m_result = result;
        return;
    }

    if (deferred && isGpuDeformationActive()) {
        m_mapper->SetGpuEnabled(false);
        return;
    }
    m_mapper->SetDeformationMode(0);
    m_mapper->SetBoundsPadding(0.0);
    if (!result) {
        if (m_cpuPointsModified)
            restore();
        m_result.reset();
        return;
    }
    for (vtkIdType i = 0; i < count; ++i) {
        std::array<double, 3> evaluated{};
        if (deferred && !result->compiledModel->evaluatePointMm(
                uint32_t(i), result->nodeDofs.constData(), result->nodeDofs.size(), evaluated)) {
            restore();
            m_result.reset();
            return;
        }
        const double *delta = deferred ? evaluated.data() : result->flatDisplacementsMm.data() + 3 * i;
        double *xyz = data + 3 * i;
        m_originalMesh->GetPoint(i, xyz);
        for (int axis = 0; axis < 3; ++axis) {
            xyz[axis] += m_scale * delta[axis];
            if (!std::isfinite(xyz[axis])) {
                restore();
                m_result.reset();
                return;
            }
        }
    }
    points->Modified();
    m_displayMesh->Modified();
    m_cpuPointsModified = true;
    m_result = result;
}

void DeformationRenderer::setDeformationScale(double scale) {
    m_scale = scale;
    if (isGpuDeformationActive() && m_result && m_result->gpuDeferredPoints && m_result->compiledModel) {
        m_mapper->SetDeformationScale(scale);
        const double maxDispMm = m_result->compiledModel->estimateMaxDisplacementBoundMm(
            m_result->nodeDofs.constData(), m_result->nodeDofs.size());
        const double pad = maxDispMm * std::max(1.0, std::abs(m_scale));
        m_mapper->SetBoundsPadding(std::isfinite(pad) ? pad : 0.0);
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
    m_cpuPointsModified = false;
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
