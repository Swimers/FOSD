#pragma once
#include "core/models/DeformationWeights.h"
#include "visualization/interfaces/VisualizationTypes.h"
#include "visualization/render/GpuCapabilityProbe.h"
#include <QVector>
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
                QString *error = nullptr, core::DeformationStatisticsPtr *outStats = nullptr);
    bool lastReductionUsedGpuCompute() const { return m_lastUsedCompute; }
    void ReleaseGraphicsResources(vtkWindow *window = nullptr);
    static bool reduce(const core::CompiledDeformationModel &model,
                       const QVector<double> &dofs, ScalarField field,
                       ScalarValueMode valueMode, double &minimum, double &maximum,
                       QString *error = nullptr, core::DeformationStatisticsPtr *outStats = nullptr);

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
    uint64_t m_modelUid = 0;
    size_t m_entryCount = 0;
    size_t m_spanCount = 0;
    size_t m_offsetCount = 0;
    core::WeightEntry m_first{}, m_last{};
    std::array<double, 3> m_firstOffset{}, m_lastOffset{};
    size_t m_vertexCount = 0;
};
} // namespace fosd::visualization
