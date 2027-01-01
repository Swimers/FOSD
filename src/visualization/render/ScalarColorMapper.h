#pragma once
#include "visualization/interfaces/VisualizationTypes.h"
#include "visualization/render/GpuCapabilityProbe.h"
#include <vtkSmartPointer.h>
#include <memory>
class vtkDoubleArray;
class vtkLookupTable;
class vtkPolyData;
class vtkPolyDataMapper;
class vtkRenderWindow;

namespace fosd {
namespace visualization {
class DeformationPolyDataMapper;
class GpuScalarReducer;

class ScalarColorMapper final {
public:
    ScalarColorMapper();
    ~ScalarColorMapper();

    void setScalarField(ScalarField field);
    void setColorRangeMode(ColorRangeMode mode);
    void setColorRange(double minimum, double maximum);
    bool setSettings(const ScalarColorSettings &settings, QString *error = nullptr);

    ScalarColorSettings settings() const { return m_settings; }
    ScalarColorRange range() const { return m_range; }
    bool lastReductionUsedGpuCompute() const;

    bool applyResult(const core::CalculationResultPtr &result, 
                     vtkPolyData *displayMesh,
                     vtkPolyDataMapper *mapper, 
                     QString *error = nullptr);
    bool applyField(const PointScalarField &field, 
                    vtkPolyData *displayMesh,
                    vtkPolyDataMapper *mapper, 
                    QString *error = nullptr);
    bool applyGpuResult(const core::CalculationResultPtr &result,
                        vtkPolyData *displayMesh, DeformationPolyDataMapper *mapper,
                        vtkRenderWindow *window = nullptr,
                        GpuAccelerationTier tier = GpuAccelerationTier::CpuFallback,
                        QString *error = nullptr,
                        core::DeformationStatisticsCache *statsCache = nullptr);
    void clear(vtkPolyData *mesh = nullptr, 
               vtkPolyDataMapper *mapper = nullptr);

private:
    void prepareArrays(vtkIdType count);
    bool applyArrays(vtkPolyData *mesh, vtkPolyDataMapper *mapper, double minimum, double maximum);
    vtkSmartPointer<vtkDoubleArray> m_scalars;
    vtkSmartPointer<vtkDoubleArray> m_rawScalars;
    vtkSmartPointer<vtkLookupTable> m_lookupTable;
    
    ScalarColorSettings m_settings;
    ScalarColorRange m_range;
    std::unique_ptr<GpuScalarReducer> m_reducer;
    bool m_gpuLutValid = false;
    const void *m_gpuLutMapper = nullptr;
    double m_gpuLutHueStart = 0.0;
    double m_gpuLutHueEnd = 0.0;
    double m_gpuLutMin = 0.0;
    double m_gpuLutMax = 0.0;
};
} // namespace visualization
} // namespace fosd
