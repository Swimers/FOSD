#include "ScalarColorMapper.h"
#include "DeformationPolyDataMapper.h"
#include "GpuScalarReducer.h"
#include <vtkDoubleArray.h>
#include <vtkLookupTable.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace fosd {
namespace visualization {

namespace {
const char *rawName = "FOSD.RawScalars";
const char *mappedName = "FOSD.ColorScalars";
bool fail(QString *error, const QString &message) {
    if (error)
        *error = message;
    return false;
}

bool validField(ScalarField field) {
    return field == ScalarField::DisplacementX || 
           field == ScalarField::DisplacementY ||
           field == ScalarField::DisplacementZ || 
           field == ScalarField::Magnitude ||
           field == ScalarField::Custom;
}
} // namespace

ScalarColorMapper::ScalarColorMapper() : m_lookupTable(vtkSmartPointer<vtkLookupTable>::New()), m_reducer(std::make_unique<GpuScalarReducer>()) {
}

ScalarColorMapper::~ScalarColorMapper() = default;
bool ScalarColorMapper::lastReductionUsedGpuCompute() const {
    return m_reducer && m_reducer->lastReductionUsedGpuCompute();
}
bool ScalarColorMapper::setSettings(const ScalarColorSettings &settings, QString *error) {
    if (error)
        error->clear();

    if (!validField(settings.field) ||
        (settings.mappingMode != ScalarMappingMode::Normalized && settings.mappingMode != ScalarMappingMode::Physical) ||
        (settings.valueMode != ScalarValueMode::Signed && settings.valueMode != ScalarValueMode::Absolute) ||
        (settings.rangeMode != ColorRangeMode::Automatic && settings.rangeMode != ColorRangeMode::Manual))
        return fail(error, QStringLiteral("Unknown scalar mapping mode or field"));

    if (!std::isfinite(settings.minimum) || !std::isfinite(settings.maximum) ||
        settings.minimum >= settings.maximum)
        return fail(error, QStringLiteral("Color range requires finite minimum < maximum"));

    if (!std::isfinite(settings.hueStart) || !std::isfinite(settings.hueEnd) ||
        settings.hueStart < 0 || settings.hueStart > 1 || settings.hueEnd < 0 ||
        settings.hueEnd > 1)
        return fail(error, QStringLiteral("Hue endpoints must be in [0, 1]"));

    m_settings = settings;
    return true;
}

void ScalarColorMapper::setScalarField(ScalarField field) {
    auto settings = m_settings;
    settings.field = field;
    setSettings(settings);
}

void ScalarColorMapper::setColorRangeMode(ColorRangeMode mode) {
    auto settings = m_settings;
    settings.rangeMode = mode;
    setSettings(settings);
}

void ScalarColorMapper::setColorRange(double minimum, double maximum) {
    auto settings = m_settings;
    settings.minimum = minimum;
    settings.maximum = maximum;
    setSettings(settings);
}

bool ScalarColorMapper::applyResult(const core::CalculationResultPtr &result, 
                                    vtkPolyData *mesh,
                                    vtkPolyDataMapper *mapper, 
                                    QString *error) {
    if (!m_settings.enabled) {
        clear(mesh, mapper);
        if (error)
            error->clear();
        return true;
    }

    if (!result || m_settings.field == ScalarField::Custom) {
        clear(mesh, mapper);
        return fail(error, QStringLiteral("No displacement field available"));
    }

    if (error)
        error->clear();
    const auto count = mesh ? mesh->GetNumberOfPoints() : 0;
    if (!mapper || count <= 0 || result->flatDisplacementsMm.size() != size_t(count) * 3) {
        clear(mesh, mapper);
        return fail(error, QStringLiteral("Displacements must cover every model point"));
    }
    const bool trusted = result->statistics && result->statistics->matchesResult(
        result->modelRevision, result->configurationRevision, result->revision,
        core::StatPrecision::Double);
    prepareArrays(count);
    auto *raw = m_rawScalars->GetPointer(0);
    auto *mapped = m_scalars->GetPointer(0);
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -minimum;
    const bool absolute = m_settings.valueMode == ScalarValueMode::Absolute;
    for (vtkIdType i = 0; i < count; ++i) {
        const auto *d = result->flatDisplacementsMm.data() + 3 * i;
        const double v = m_settings.field == ScalarField::Magnitude
                             ? std::hypot(d[0], d[1], d[2]) : d[int(m_settings.field)];
        if (!trusted && (!std::isfinite(d[0]) || !std::isfinite(d[1]) ||
                         !std::isfinite(d[2]) || !std::isfinite(v))) {
            clear(mesh, mapper);
            return fail(error, QStringLiteral("Nonfinite displacement scalar"));
        }
        raw[i] = v;
        mapped[i] = absolute ? std::abs(v) : v;
        minimum = std::min(minimum, mapped[i]);
        maximum = std::max(maximum, mapped[i]);
    }
    return applyArrays(mesh, mapper, minimum, maximum);
}

bool ScalarColorMapper::applyGpuResult(const core::CalculationResultPtr &result,
                                       vtkPolyData *displayMesh,
                                       DeformationPolyDataMapper *mapper,
                                       vtkRenderWindow *window,
                                       GpuAccelerationTier tier,
                                       QString *error,
                                       core::DeformationStatisticsCache *statsCache) {
    if (!result || !result->gpuDeferredPoints || !result->compiledModel || !mapper)
        return fail(error, QStringLiteral("GPU scalar result lacks compiled deformation data"));
    if (!m_settings.enabled || m_settings.field == ScalarField::Custom) {
        clear(displayMesh, mapper);
        return true;
    }

    const bool needReduction =
        (m_settings.mappingMode == ScalarMappingMode::Normalized) ||
        (m_settings.rangeMode == ColorRangeMode::Automatic);

    double minimum = m_settings.minimum;
    double maximum = m_settings.maximum;
    if (needReduction) {
        const bool absolute = m_settings.valueMode == ScalarValueMode::Absolute;
        core::DeformationStatisticsPtr stats;
        if (statsCache && (!absolute || m_settings.field == ScalarField::Magnitude))
            stats = statsCache->find(result->modelRevision, result->configurationRevision,
                                     result->revision);
        if (!stats || !stats->rangeForField(int(m_settings.field), absolute, minimum, maximum)) {
            if (!m_reducer->reduce(*result->compiledModel, result->nodeDofs, m_settings.field,
                                   m_settings.valueMode, window, tier, minimum, maximum, error,
                                   &stats)) {
                clear(displayMesh, mapper);
                return false;
            }
            if (statsCache && stats) {
                auto stamped = std::make_shared<core::DeformationStatistics>(*stats);
                stamped->modelRevision = result->modelRevision;
                stamped->configurationRevision = result->configurationRevision;
                stamped->resultRevision = result->revision;
                statsCache->store(stamped);
            }
        }
    }

    ScalarColorRange range;
    range.dataMinimum = minimum;
    range.dataMaximum = maximum;
    double shaderMin = minimum;
    double shaderMax = maximum;
    if (m_settings.mappingMode == ScalarMappingMode::Normalized) {
        range.lookupMinimum = 0.0;
        range.lookupMaximum = 1.0;
        // Vertex shader outputs raw physical scalars; normalize [dataMin, dataMax] -> [0, 1] in fragment shader.
        shaderMin = minimum;
        shaderMax = maximum;
    } else if (m_settings.rangeMode == ColorRangeMode::Manual) {
        range.lookupMinimum = m_settings.minimum;
        range.lookupMaximum = m_settings.maximum;
        shaderMin = range.lookupMinimum;
        shaderMax = range.lookupMaximum;
    } else {
        range.lookupMinimum = minimum;
        range.lookupMaximum = maximum;
        if (minimum == maximum) {
            const double padding = std::max(1.0, std::abs(minimum) * 1e-6);
            if (std::isfinite(maximum + padding))
                range.lookupMaximum += padding;
            else
                range.lookupMinimum -= padding;
        }
        shaderMin = range.lookupMinimum;
        shaderMax = range.lookupMaximum;
    }
    const bool lutChanged = !m_gpuLutValid || m_gpuLutMapper != mapper ||
                            m_gpuLutHueStart != m_settings.hueStart ||
                            m_gpuLutHueEnd != m_settings.hueEnd ||
                            m_gpuLutMin != range.lookupMinimum ||
                            m_gpuLutMax != range.lookupMaximum;
    if (lutChanged) {
        m_lookupTable->SetNumberOfTableValues(256);
        m_lookupTable->SetHueRange(m_settings.hueStart, m_settings.hueEnd);
        m_lookupTable->SetTableRange(range.lookupMinimum, range.lookupMaximum);
        m_lookupTable->ForceBuild();
        mapper->SetScalarLookupTable(m_lookupTable);
        m_gpuLutValid = true;
        m_gpuLutMapper = mapper;
        m_gpuLutHueStart = m_settings.hueStart;
        m_gpuLutHueEnd = m_settings.hueEnd;
        m_gpuLutMin = range.lookupMinimum;
        m_gpuLutMax = range.lookupMaximum;
    }
    mapper->SetScalarField(int(m_settings.field));
    mapper->SetScalarValueMode(m_settings.valueMode == ScalarValueMode::Absolute ? 1 : 0);
    mapper->SetScalarRange(shaderMin, shaderMax);
    mapper->SetScalarColorEnabled(true);
    mapper->ScalarVisibilityOff();
    m_range = range;
    return true;
}

bool ScalarColorMapper::applyField(const PointScalarField &field, 
                                   vtkPolyData *mesh,
                                   vtkPolyDataMapper *mapper, 
                                   QString *error) {
    if (error)
        error->clear();
    if (!m_settings.enabled) {
        clear(mesh, mapper);
        return true;
    }
    if (!mesh || 
        !mapper || 
        !mesh->GetNumberOfPoints() || 
        field.id.isEmpty() ||
        field.values.size() != mesh->GetNumberOfPoints()) {
        clear(mesh, mapper);
        return fail(error, QStringLiteral("Scalar field must cover every model point"));
    }

    const vtkIdType count = mesh->GetNumberOfPoints();
    prepareArrays(count);
    auto *raw = m_rawScalars.GetPointer();
    auto *mapped = m_scalars.GetPointer();

    double minimum = std::numeric_limits<double>::max(),
           maximum = std::numeric_limits<double>::lowest();
    auto value = field.values.constBegin();

    for (vtkIdType id = 0; id < count; ++id, ++value) {
        if (value == field.values.constEnd() || 
            value.key() != id ||
            !std::isfinite(value.value())) {
            clear(mesh, mapper);
            return fail(
                error,
                QStringLiteral("Missing or nonfinite scalar at point %1").arg(qlonglong(id)));
        }

        raw->SetValue(id, value.value());
        const double transformed = m_settings.valueMode == ScalarValueMode::Absolute
                                       ? std::abs(value.value())
                                       : value.value();
        mapped->SetValue(id, transformed);
        minimum = std::min(minimum, transformed);
        maximum = std::max(maximum, transformed);
    }
    return applyArrays(mesh, mapper, minimum, maximum);
}

void ScalarColorMapper::prepareArrays(vtkIdType count) {
    if (!m_rawScalars) {
        m_rawScalars = vtkSmartPointer<vtkDoubleArray>::New();
        m_rawScalars->SetName(rawName);
        m_scalars = vtkSmartPointer<vtkDoubleArray>::New();
        m_scalars->SetName(mappedName);
    }
    m_rawScalars->SetNumberOfValues(count);
    m_scalars->SetNumberOfValues(count);
}

bool ScalarColorMapper::applyArrays(vtkPolyData *mesh, vtkPolyDataMapper *mapper,
                                    double minimum, double maximum) {
    if (auto *gpu = dynamic_cast<DeformationPolyDataMapper *>(mapper))
        gpu->SetScalarColorEnabled(false);
    const auto count = mesh->GetNumberOfPoints();
    auto *raw = m_rawScalars.GetPointer();
    auto *mapped = m_scalars.GetPointer();

    ScalarColorRange range;
    range.dataMinimum = minimum;
    range.dataMaximum = maximum;
    if (m_settings.mappingMode == ScalarMappingMode::Normalized) {  //归一化
        const double span = maximum - minimum;
        for (vtkIdType id = 0; id < count; ++id) {
            const double value = mapped->GetValue(id);
            // Match legacy min/max normalization, including constant fields.
            const double normalized = span < 1e-12 ? 0.0
                                                   : std::isfinite(span)
                                                         ? (value - minimum) / span
                                                         : (value * 0.5 - minimum * 0.5) /
                                                               (maximum * 0.5 - minimum * 0.5);
            mapped->SetValue(id, normalized);
        }
        range.lookupMinimum = 0;
        range.lookupMaximum = 1;
    } else if (m_settings.rangeMode == ColorRangeMode::Manual) {    // 设定范围
        range.lookupMinimum = m_settings.minimum;
        range.lookupMaximum = m_settings.maximum;
    } else {                                                        // 去极值范围
        range.lookupMinimum = minimum;
        range.lookupMaximum = maximum;
        if (minimum == maximum) {
            const double padding = std::max(1.0, std::abs(minimum) * 1e-6);
            if (std::isfinite(maximum + padding))
                range.lookupMaximum += padding;
            else
                range.lookupMinimum -= padding;
        }
    }

    raw->Modified();
    mapped->Modified();
    const bool mapperNeedsReset =
        !mapper->GetScalarVisibility() || mapper->GetLookupTable() != m_lookupTable.GetPointer();

    m_lookupTable->SetNumberOfTableValues(256);                              // 生成 256 级离散色阶
    m_lookupTable->SetHueRange(m_settings.hueStart, m_settings.hueEnd);      // 色相插值区间，默认蓝→红
    m_lookupTable->SetTableRange(range.lookupMinimum, range.lookupMaximum);  // 数值→颜色的映射范围
    if (mapperNeedsReset) {
        m_lookupTable->Modified();
        m_lookupTable->ForceBuild();                                         // 切换/恢复着色时强制重建色表并推进 MTime
    } else
        m_lookupTable->Build();                                              // 按以上参数重建色表

    auto *pointData = mesh->GetPointData();
    pointData->RemoveArray(rawName);     // 先删同名数组，避免重复累积
    pointData->RemoveArray(mappedName);
    pointData->AddArray(raw);            // 原始物理值，供图例/取值使用
    pointData->AddArray(mapped);         // 变换后的值，实际驱动着色
    pointData->SetActiveScalars(mappedName);
    pointData->Modified();

    mapper->ClearColorArrays();                             // 清除旧色坐标/纹理缓存，避免 VTK 8.2 复用过期状态
    mapper->SetLookupTable(m_lookupTable);                  // 绑定色表
    mapper->SetScalarModeToUsePointFieldData();             // 标量取自点数据数组
    mapper->SelectColorArray(mappedName);                   // 选用变换后的那份数组
    mapper->SetColorModeToMapScalars();                     // 按标量查表取色，而非直接 RGB
    mapper->InterpolateScalarsBeforeMappingOn();            // 顶点色之间插值，色带平滑
    mapper->SetScalarRange(range.lookupMinimum, range.lookupMaximum);  // 标量范围与色表一致
    mapper->UseLookupTableScalarRangeOn();                  // 以 LUT 自身范围为准
    mapper->ScalarVisibilityOn();                           // 启用标量着色
    
    m_range = range;
    mesh->Modified();
    mapper->Modified();
    return true;
}

void ScalarColorMapper::clear(vtkPolyData *mesh, vtkPolyDataMapper *mapper) {
    if (auto *deformationMapper = dynamic_cast<DeformationPolyDataMapper *>(mapper))
        deformationMapper->SetScalarColorEnabled(false);
    if (mapper) {
        mapper->ScalarVisibilityOff();  // 关闭mapper映射
        mapper->ClearColorArrays();     // 清除内部色坐标与映射缓存
        mapper->Modified();
    }
    if (mesh) {
        auto *pointData = mesh->GetPointData();
        pointData->RemoveArray(rawName);
        pointData->RemoveArray(mappedName);
        pointData->SetScalars(nullptr);
        pointData->Modified();
        mesh->Modified();
    }
     
    m_scalars = nullptr;
    m_rawScalars = nullptr;
    m_range = ScalarColorRange();
    m_gpuLutValid = false;
    m_gpuLutMapper = nullptr;
}
} // namespace visualization
} // namespace fosd
