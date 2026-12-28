#include "DeformationPolyDataMapper.h"
#include <vtkActor.h>
#include <vtkDataObject.h>
#include <vtkFloatArray.h>
#include <vtkObjectFactory.h>
#include <vtkOpenGLBufferObject.h>
#include <vtkOpenGLHelper.h>
#include <vtkOpenGLRenderWindow.h>
#include <vtkPointData.h>
#include <vtkRenderer.h>
#include <vtkPolyData.h>
#include <vtkLookupTable.h>
#include <vtkShader.h>
#include <vtkShaderProgram.h>
#include <vtkTextureObject.h>
#include <vtkWindow.h>
#include <algorithm>
#include <vector>

namespace fosd::visualization {
vtkStandardNewMacro(DeformationPolyDataMapper);
DeformationPolyDataMapper::DeformationPolyDataMapper() = default;
DeformationPolyDataMapper::~DeformationPolyDataMapper() = default;

double *DeformationPolyDataMapper::GetBounds() {
    double *bounds = vtkOpenGLPolyDataMapper::GetBounds();
    if (!m_gpuEnabled || m_boundsPadding <= 0.0 || !bounds)
        return bounds;
    for (int axis = 0; axis < 3; ++axis) {
        m_paddedBounds[axis * 2] = bounds[axis * 2] - m_boundsPadding;
        m_paddedBounds[axis * 2 + 1] = bounds[axis * 2 + 1] + m_boundsPadding;
    }
    return m_paddedBounds;
}

void DeformationPolyDataMapper::SetCompiledModel(core::CompiledDeformationModelPtr model) {
    if (m_model == model)
        return;
    m_model = std::move(model);
    m_tboDirty = true;
    m_attributeModel = nullptr;
    this->Modified();
}

void DeformationPolyDataMapper::SetDofs(const QVector<double> &dofs) {
    m_dofs = dofs;
}

void DeformationPolyDataMapper::SetDeformationScale(double scale) {
    m_scale = scale;
}

void DeformationPolyDataMapper::SetGeometryMode(core::GeometrySource mode) {
    m_mode = mode;
    m_modeValue = mode == core::GeometrySource::SurfacePositions ? 2 : 1;
}

void DeformationPolyDataMapper::SetScalarColorEnabled(bool enabled) {
    m_scalarColorEnabled = enabled;
    this->Modified();
}
void DeformationPolyDataMapper::SetScalarField(int field) {
    m_scalarField = field;
    this->Modified();
}
void DeformationPolyDataMapper::SetScalarValueMode(int mode) {
    m_scalarValueMode = mode;
    this->Modified();
}
void DeformationPolyDataMapper::SetScalarRange(double minimum, double maximum) {
    m_scalarMinimum = minimum;
    m_scalarMaximum = maximum;
    this->Modified();
}
void DeformationPolyDataMapper::SetScalarLookupTable(vtkLookupTable *table) {
    if (!table)
        return;
    table->Build();
    double rgba[4];
    for (int i = 0; i < 256; ++i) {
        table->GetTableValue(i, rgba);
        for (int c = 0; c < 4; ++c)
            m_lutBytes[size_t(i * 4 + c)] = static_cast<unsigned char>(std::clamp(rgba[c], 0.0, 1.0) * 255.0 + 0.5);
    }
    m_lutDirty = true;
    this->Modified();
}

void DeformationPolyDataMapper::SetGpuEnabled(bool enabled) {
    m_gpuEnabled = enabled && !qEnvironmentVariableIsSet("FOSD_FORCE_SHADER_FAIL");
    m_shaderFaulted = false;
    m_modeValue = enabled ? m_modeValue : 0;
    this->Modified();
}

void DeformationPolyDataMapper::AttachPointAttributes(vtkPolyData *mesh) {
    if (!mesh || !m_model || m_attributeModel == m_model.get())
        return;
    const vtkIdType pointCount = mesh->GetNumberOfPoints();
    if (pointCount != vtkIdType(m_model->vertexCount) ||
        m_model->spans.size() < size_t(pointCount) ||
        m_model->constOffset.size() < size_t(pointCount)) {
        m_shaderFaulted = true;
        return;
    }
    auto spans = vtkSmartPointer<vtkFloatArray>::New();
    spans->SetName("FOSD_Span");
    spans->SetNumberOfComponents(3);
    spans->SetNumberOfTuples(pointCount);
    auto offsets = vtkSmartPointer<vtkFloatArray>::New();
    offsets->SetName("FOSD_ConstOffset");
    offsets->SetNumberOfComponents(3);
    offsets->SetNumberOfTuples(pointCount);
    for (vtkIdType i = 0; i < pointCount; ++i) {
        const auto span = m_model->spans[size_t(i)];
        spans->SetTuple3(i, float(span.offset & 0xffffu), float(span.offset >> 16),
                         float(span.count));
        const auto offset = m_model->constOffset[size_t(i)];
        offsets->SetTuple3(i, float(offset[0]), float(offset[1]), float(offset[2]));
    }
    mesh->GetPointData()->RemoveArray("FOSD_Span");
    mesh->GetPointData()->RemoveArray("FOSD_ConstOffset");
    mesh->GetPointData()->AddArray(spans);
    mesh->GetPointData()->AddArray(offsets);
    this->MapDataArrayToVertexAttribute("aFosdSpan", "FOSD_Span",
                                        vtkDataObject::FIELD_ASSOCIATION_POINTS);
    this->MapDataArrayToVertexAttribute("aFosdConstOffset", "FOSD_ConstOffset",
                                        vtkDataObject::FIELD_ASSOCIATION_POINTS);
    m_attributeModel = m_model.get();
}

void DeformationPolyDataMapper::RenderPieceStart(vtkRenderer *ren, vtkActor *act) {
    if (m_gpuEnabled && m_model) {
        auto *window = ren ? vtkOpenGLRenderWindow::SafeDownCast(ren->GetRenderWindow()) : nullptr;
        if (!window) {
            m_shaderFaulted = true;
            m_gpuEnabled = false;
        } else {
            if (m_contextWindow != window) {
                m_contextWindow = window;
                m_tboDirty = true;
                m_lutDirty = true;
            }
            if (m_tboDirty) {
                if (!m_weightBuffer)
                    m_weightBuffer = vtkSmartPointer<vtkOpenGLBufferObject>::New();
                std::vector<core::GpuWeightEntry> packed = m_model->packGpuWeights();
                if (packed.empty())
                    packed.push_back({0.f, 0.f, 0.f, 0.f});
                if (!m_weightBuffer->Upload(packed, vtkOpenGLBufferObject::TextureBuffer)) {
                    m_shaderFaulted = true;
                    m_gpuEnabled = false;
                } else {
                    if (!m_weightTexture)
                        m_weightTexture = vtkSmartPointer<vtkTextureObject>::New();
                    m_weightTexture->SetContext(window);
                    if (!m_weightTexture->CreateTextureBuffer(
                            static_cast<unsigned int>(packed.size()), 4, VTK_FLOAT,
                            m_weightBuffer)) {
                        m_shaderFaulted = true;
                        m_gpuEnabled = false;
                    } else {
                        m_tboDirty = false;
                    }
                }
            }
            if (m_gpuEnabled && m_weightTexture)
                m_weightTexture->Activate();
            if (m_scalarColorEnabled) {
                if (!m_lutTexture)
                    m_lutTexture = vtkSmartPointer<vtkTextureObject>::New();
                if (m_lutDirty) {
                    m_lutTexture->SetContext(window);
                    if (!m_lutTexture->Create2DFromRaw(256, 1, 4, VTK_UNSIGNED_CHAR,
                                                       m_lutBytes.data())) {
                        m_shaderFaulted = true;
                    } else {
                        m_lutTexture->SetWrapS(vtkTextureObject::ClampToEdge);
                        m_lutTexture->SetWrapT(vtkTextureObject::ClampToEdge);
                        m_lutTexture->SetLinearMagnification(true);
                        m_lutTexture->SetMinificationFilter(vtkTextureObject::Linear);
                        m_lutDirty = false;
                    }
                }
                if (m_lutTexture && !m_shaderFaulted)
                    m_lutTexture->Activate();
            }
        }
    }
    vtkOpenGLPolyDataMapper::RenderPieceStart(ren, act);
}

void DeformationPolyDataMapper::RenderPieceFinish(vtkRenderer *ren, vtkActor *act) {
    if (m_weightTexture && m_weightTexture->IsBound())
        m_weightTexture->Deactivate();
    if (m_lutTexture && m_lutTexture->IsBound())
        m_lutTexture->Deactivate();
    vtkOpenGLPolyDataMapper::RenderPieceFinish(ren, act);
}

void DeformationPolyDataMapper::ReleaseGraphicsResources(vtkWindow *window) {
    if (m_weightTexture)
        m_weightTexture->ReleaseGraphicsResources(window);
    if (m_lutTexture)
        m_lutTexture->ReleaseGraphicsResources(window);
    if (m_weightBuffer)
        m_weightBuffer->ReleaseGraphicsResources();
    m_weightTexture = nullptr;
    m_weightBuffer = nullptr;
    m_lutTexture = nullptr;
    m_contextWindow = nullptr;
    m_tboDirty = true;
    m_lutDirty = true;
    vtkOpenGLPolyDataMapper::ReleaseGraphicsResources(window);
}

void DeformationPolyDataMapper::ReplaceShaderValues(
    std::map<vtkShader::Type, vtkShader *> shaders, vtkRenderer *ren, vtkActor *act) {
    vtkOpenGLPolyDataMapper::ReplaceShaderValues(shaders, ren, act);
    if (!m_gpuEnabled)
        return;
    auto vertexIt = shaders.find(vtkShader::Vertex);
    if (vertexIt == shaders.end() || !vertexIt->second) {
        m_shaderFaulted = true;
        return;
    }
    std::string source = vertexIt->second->GetSource();
    const std::string declaration =
        "\n// FOSD deformation declarations\n"
        "in vec3 aFosdSpan; in vec3 aFosdConstOffset;\n"
        "uniform samplerBuffer uFosdWeightTbo;\n"
        "uniform int uFosdMode; uniform float uFosdScale;\n"
        "uniform int uFosdDofCount; uniform float uFosdDofs[64];\n"
        "uniform int uFosdColorEnabled; uniform int uFosdScalarField;\n"
        "uniform int uFosdValueMode; out float vFosdScalarVSOutput;\n";
    auto dec = source.find("//VTK::PositionVC::Dec");
    if (dec == std::string::npos) {
        const auto vertexDecl = source.find("in vec4 vertexMC;");
        if (vertexDecl != std::string::npos)
            dec = vertexDecl + std::string("in vec4 vertexMC;").size();
    }
    auto impl = source.find("//VTK::PositionVC::Impl");
    bool hasPositionMarker = impl != std::string::npos;
    bool hasVertexTransform = true;
    if (!hasPositionMarker) {
        impl = source.find("vertexVCVSOutput = MCVCMatrix * vertexMC;");
        if (impl == std::string::npos) {
            impl = source.find("gl_Position = MCDCMatrix * vertexMC;");
            hasVertexTransform = false;
        }
    }
    if (dec == std::string::npos || impl == std::string::npos) {
        m_shaderFaulted = true;
        return;
    }
    source.insert(dec, declaration);
    if (hasPositionMarker)
        impl = source.find("//VTK::PositionVC::Impl");
    else
        impl = source.find(hasVertexTransform ? "vertexVCVSOutput = MCVCMatrix * vertexMC;"
                                             : "gl_Position = MCDCMatrix * vertexMC;");
    const std::string body =
        "//VTK::PositionVC::Impl\n"
        "vec3 fosdAcc = aFosdConstOffset;\n"
        "if (uFosdMode != 0) {\n"
        "  int fosdBase = int(aFosdSpan.x + 0.5) + (int(aFosdSpan.y + 0.5) << 16);\n"
        "  int fosdCount = int(aFosdSpan.z + 0.5);\n"
        "  for (int fosdK = 0; fosdK < fosdCount; ++fosdK) {\n"
        "    vec4 fosdW = texelFetch(uFosdWeightTbo, fosdBase + fosdK);\n"
        "    int fosdDof = int(fosdW.x + 0.5);\n"
        "    if (fosdDof >= 0 && fosdDof < uFosdDofCount && fosdDof < 64)\n"
        "      fosdAcc += uFosdDofs[fosdDof] * fosdW.yzw;\n"
        "  }\n"
        "}\n"
        "vec4 fosdVertexMC = vertexMC;\n"
        "if (uFosdMode == 1) fosdVertexMC = vec4(vertexMC.xyz + uFosdScale * fosdAcc, vertexMC.w);\n"
        "else if (uFosdMode == 2) fosdVertexMC = vec4(vertexMC.x, vertexMC.y, fosdAcc.z, vertexMC.w);\n"
        "vec3 fosdDispMm = (uFosdMode == 2) ? vec3(0.0, 0.0, fosdAcc.z - vertexMC.z) : fosdAcc;\n"
        "float fosdScalar = (uFosdScalarField == 0) ? fosdDispMm.x : ((uFosdScalarField == 1) ? fosdDispMm.y : ((uFosdScalarField == 2) ? fosdDispMm.z : length(fosdDispMm)));\n"
        "vFosdScalarVSOutput = (uFosdValueMode == 1) ? abs(fosdScalar) : fosdScalar;\n";
    if (hasPositionMarker)
        source.replace(impl, std::string("//VTK::PositionVC::Impl").size(), body);
    else
        source.insert(impl, body);
    const std::string vcTransform = "vertexVCVSOutput = MCVCMatrix * vertexMC;";
    const std::string dcTransform = "gl_Position = MCDCMatrix * vertexMC;";
    const auto vcPos = source.find(vcTransform);
    if (vcPos != std::string::npos)
        source.replace(vcPos, vcTransform.size(), "vertexVCVSOutput = MCVCMatrix * fosdVertexMC;");
    const auto dcPos = source.find(dcTransform);
    if (dcPos != std::string::npos)
        source.replace(dcPos, dcTransform.size(), "gl_Position = MCDCMatrix * fosdVertexMC;");
    vertexIt->second->SetSource(source);

    auto fragmentIt = shaders.find(vtkShader::Fragment);
    if (fragmentIt != shaders.end() && fragmentIt->second) {
        std::string fragment = fragmentIt->second->GetSource();
        if (fragment.find("vertexVCVSOutput") != std::string::npos) {
            const auto normalDec = fragment.find("//VTK::Normal::Dec");
            if (normalDec != std::string::npos && fragment.find("uniform int uFosdMode") == std::string::npos)
                fragment.insert(normalDec, "uniform int uFosdMode;\n");
            const auto fragmentDec = fragment.find("//VTK::Color::Dec");
            if (fragmentDec != std::string::npos && fragment.find("uFosdLutTex") == std::string::npos)
                fragment.insert(fragmentDec,
                    "uniform int uFosdColorEnabled; uniform float uFosdScalarMin; uniform float uFosdScalarMax;\n"
                    "uniform sampler2D uFosdLutTex; in float vFosdScalarVSOutput;\n");
            const auto normalInit = fragment.find("vec3 normalVCVSOutput = normalize(cross(fdx,fdy));");
            if (normalInit != std::string::npos) {
                const std::string normal =
                    "\nif (uFosdMode != 0) {\n"
                    "  vec3 fosdDx = dFdx(vertexVCVSOutput.xyz);\n"
                    "  vec3 fosdDy = dFdy(vertexVCVSOutput.xyz);\n"
                    "  vec3 fosdN = cross(fosdDx, fosdDy);\n"
                    "  float fosdNl = length(fosdN);\n"
                    "  if (fosdNl > 1e-12) {\n"
                    "    fosdN /= fosdNl;\n"
                    "    if (!gl_FrontFacing) fosdN = -fosdN;\n"
                    "    normalVCVSOutput = fosdN;\n"
                    "  }\n"
                    "}\n";
                fragment.insert(normalInit + std::string("vec3 normalVCVSOutput = normalize(cross(fdx,fdy));").size(), normal);
            }
            const auto colorImpl = fragment.find("//VTK::Color::Impl");
            if (colorImpl != std::string::npos) {
                const std::string colorCode =
                    "// FOSD scalar LUT\n"
                    "if (uFosdColorEnabled == 1) {\n"
                    "  float fosdDen = max(uFosdScalarMax - uFosdScalarMin, 1e-12);\n"
                    "  float fosdT = (uFosdScalarMax - uFosdScalarMin < 1e-12) ? 0.0 : clamp((vFosdScalarVSOutput - uFosdScalarMin) / fosdDen, 0.0, 1.0);\n"
                    "  diffuseColor = texture(uFosdLutTex, vec2(fosdT, 0.5)).rgb;\n"
                    "}\n";
                fragment.insert(colorImpl + std::string("//VTK::Color::Impl").size(), colorCode);
            }
            fragmentIt->second->SetSource(fragment);
        }
    }
}

void DeformationPolyDataMapper::SetMapperShaderParameters(vtkOpenGLHelper &cellBO,
                                                           vtkRenderer *ren, vtkActor *act) {
    vtkOpenGLPolyDataMapper::SetMapperShaderParameters(cellBO, ren, act);
    if (!m_gpuEnabled || !cellBO.Program || !m_weightTexture)
        return;
    cellBO.Program->SetUniformi("uFosdWeightTbo", m_weightTexture->GetTextureUnit());
    cellBO.Program->SetUniformi("uFosdMode", m_modeValue);
    cellBO.Program->SetUniformf("uFosdScale", float(m_scale));
    const int count = std::min(64, int(m_dofs.size()));
    cellBO.Program->SetUniformi("uFosdDofCount", count);
    cellBO.Program->SetUniformi("uFosdColorEnabled", m_scalarColorEnabled && m_lutTexture ? 1 : 0);
    cellBO.Program->SetUniformi("uFosdScalarField", m_scalarField);
    cellBO.Program->SetUniformi("uFosdValueMode", m_scalarValueMode);
    cellBO.Program->SetUniformf("uFosdScalarMin", float(m_scalarMinimum));
    cellBO.Program->SetUniformf("uFosdScalarMax", float(m_scalarMaximum));
    if (m_scalarColorEnabled && m_lutTexture)
        cellBO.Program->SetUniformi("uFosdLutTex", m_lutTexture->GetTextureUnit());
    if (count > 0) {
        std::vector<float> dofs;
        dofs.reserve(size_t(count));
        for (int i = 0; i < count; ++i)
            dofs.push_back(float(m_dofs[i]));
        cellBO.Program->SetUniform1fv("uFosdDofs", count, dofs.data());
    }
}
}
