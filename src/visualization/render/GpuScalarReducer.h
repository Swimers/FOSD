#pragma once
#include "core/models/DeformationWeights.h"
#include "visualization/interfaces/VisualizationTypes.h"
#include "visualization/render/GpuCapabilityProbe.h"
#include <QVector>
class vtkPolyData;
class vtkRenderWindow;
class vtkWindow;

namespace fosd::visualization {
class GpuScalarReducer final {
public:
    GpuScalarReducer();
    ~GpuScalarReducer();
    bool reduce(const core::CompiledDeformationModel &model, const QVector<double> &dofs,
                ScalarField field, ScalarValueMode valueMode, vtkRenderWindow *window,
                GpuAccelerationTier tier, double &minimum, double &maximum,
                QString *error = nullptr, vtkPolyData *originalMesh = nullptr);
    bool lastReductionUsedGpuCompute() const { return m_lastUsedCompute; }
    void ReleaseGraphicsResources(vtkWindow *window = nullptr);
    static bool reduce(const core::CompiledDeformationModel &model,
                       const QVector<double> &dofs, ScalarField field,
                       ScalarValueMode valueMode, double &minimum, double &maximum,
                       QString *error = nullptr, vtkPolyData *originalMesh = nullptr);

private:
    void releaseBuffers();

    bool m_lastUsedCompute = false;
    vtkRenderWindow *m_window = nullptr;
    quint64 m_modelRevision = 0;
    quint64 m_configurationRevision = 0;
    QString m_algorithmId;
    unsigned int m_program = 0;
    unsigned int m_spans = 0;
    unsigned int m_weights = 0;
    unsigned int m_offsets = 0;
    unsigned int m_partial = 0;
    size_t m_vertexCount = 0;
};
} // namespace fosd::visualization
