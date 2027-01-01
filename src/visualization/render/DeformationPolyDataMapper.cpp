#include "DeformationPolyDataMapper.h"
#include <vtkActor.h>
#include <vtkDataObject.h>
#include <vtkFloatArray.h>
#include <vtkLookupTable.h>
#include <vtkObjectFactory.h>
#include <vtkOpenGLBufferObject.h>
#include <vtkOpenGLHelper.h>
#include <vtkOpenGLRenderWindow.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkRenderer.h>
#include <vtkShader.h>
#include <vtkShaderProgram.h>
#include <vtkTextureObject.h>
#include <vtkWindow.h>
#include <algorithm>
#include <vector>

namespace fosd::visualization {
vtkStandardNewMacro(DeformationPolyDataMapper);

DeformationPolyDataMapper::DeformationPolyDataMapper() {
    // Keep vertexMC in exact model millimetres so GPU displacement addition matches CPU.
    this->SetVBOShiftScaleMethod(vtkPolyDataMapper::DISABLE_SHIFT_SCALE);
    m_lutBytes.fill(255);
}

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

void DeformationPolyDataMapper::SetScalarColorEnabled(bool enabled) {
    m_scalarColorEnabled = enabled;
}

void DeformationPolyDataMapper::SetScalarField(int field) {
    m_scalarField = field;
}

void DeformationPolyDataMapper::SetScalarValueMode(int mode) {
    m_scalarValueMode = mode;
}

void DeformationPolyDataMapper::SetScalarRange(double minimum, double maximum) {
    m_scalarMinimum = minimum;
    m_scalarMaximum = maximum;
}

void DeformationPolyDataMapper::SetScalarLookupTable(vtkLookupTable *table) {
    if (!table)
        return;
    table->Build();
    std::array<unsigned char, 256 * 4> nextBytes{};
    double rgba[4];
    for (int i = 0; i < 256; ++i) {
        table->GetTableValue(i, rgba);
        for (int c = 0; c < 4; ++c) {
            nextBytes[size_t(i * 4 + c)] =
                static_cast<unsigned char>(std::clamp(rgba[c], 0.0, 1.0) * 255.0 + 0.5);
        }
    }
    if (nextBytes != m_lutBytes) {
        m_lutBytes = nextBytes;
        m_lutDirty = true;
    }
}

void DeformationPolyDataMapper::SetGpuEnabled(bool enabled) {
    const bool next = enabled && !qEnvironmentVariableIsSet("FOSD_FORCE_SHADER_FAIL");
    const bool changed = (m_gpuEnabled != next);
    m_gpuEnabled = next;
    m_shaderFaulted = false;
    if (!m_gpuEnabled)
        m_modeValue = 0;
    if (changed)
        this->Modified();
}

void DeformationPolyDataMapper::AttachPointAttributes(vtkPolyData *mesh) {
    if (!mesh || !m_model || m_attributeModel == m_model.get())
        return;
    const vtkIdType pointCount = mesh->GetNumberOfPoints();
    if (pointCount != vtkIdType(m_model->vertexCount) ||
        m_model->spans.size() != size_t(pointCount) ||
        m_model->constOffset.size() != size_t(pointCount)) {
        m_shaderFaulted = true;
        m_gpuEnabled = false;
        m_modeValue = 0;
        this->Modified();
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
        if (span.offset > m_model->entries.size() ||
            span.count > m_model->entries.size() - span.offset) {
            m_shaderFaulted = true;
            m_gpuEnabled = false;
            m_modeValue = 0;
            this->Modified();
            return;
        }
        spans->SetTuple3(i, float(span.offset & 0xffffu), float(span.offset >> 16),
                         float(span.count));
        const auto offset = m_model->constOffset[size_t(i)];
        offsets->SetTuple3(i, float(offset[0]), float(offset[1]), float(offset[2]));
    }
    mesh->GetPointData()->RemoveArray("FOSD_Span");
    mesh->GetPointData()->RemoveArray("FOSD_ConstOffset");
    mesh->GetPointData()->AddArray(spans);
    mesh->GetPointData()->AddArray(offsets);
    mesh->GetPointData()->Modified();
    mesh->Modified();
    this->MapDataArrayToVertexAttribute("aFosdSpan", "FOSD_Span",
                                        vtkDataObject::FIELD_ASSOCIATION_POINTS);
    this->MapDataArrayToVertexAttribute("aFosdConstOffset", "FOSD_ConstOffset",
                                        vtkDataObject::FIELD_ASSOCIATION_POINTS);
    m_attributeModel = m_model.get();
}

void DeformationPolyDataMapper::RenderPieceStart(vtkRenderer *ren, vtkActor *act) {
    if (m_gpuEnabled && m_model && m_modeValue == 1 &&
        qEnvironmentVariable("FOSD_FORCE_UPLOAD_FAIL_ONCE") == QStringLiteral("1")) {
        qunsetenv("FOSD_FORCE_UPLOAD_FAIL_ONCE");
        m_shaderFaulted = true;
        m_gpuEnabled = false;
        m_modeValue = 0;
        this->Modified();
    }
    if (m_gpuEnabled && m_model && m_modeValue == 1) {
        auto *window = ren ? vtkOpenGLRenderWindow::SafeDownCast(ren->GetRenderWindow()) : nullptr;
        if (!window) {
            m_shaderFaulted = true;
            m_gpuEnabled = false;
            m_modeValue = 0;
            this->Modified();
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
                    m_modeValue = 0;
                    this->Modified();
                } else {
                    if (!m_weightTexture)
                        m_weightTexture = vtkSmartPointer<vtkTextureObject>::New();
                    m_weightTexture->SetContext(window);
                    if (!m_weightTexture->CreateTextureBuffer(
                            static_cast<unsigned int>(packed.size()), 4, VTK_FLOAT,
                            m_weightBuffer)) {
                        m_shaderFaulted = true;
                        m_gpuEnabled = false;
                        m_modeValue = 0;
                        this->Modified();
                    } else {
                        m_tboDirty = false;
                    }
                }
            }
            if (m_gpuEnabled && m_weightTexture)
                m_weightTexture->Activate();

            // Always keep LUT texture bound when GPU shader is active so the sampler2D uniform is valid.
            if (m_gpuEnabled) {
                if (!m_lutTexture)
                    m_lutTexture = vtkSmartPointer<vtkTextureObject>::New();
                if (m_lutDirty) {
                    m_lutTexture->SetContext(window);
                    if (!m_lutTexture->Create2DFromRaw(256, 1, 4, VTK_UNSIGNED_CHAR,
                                                       m_lutBytes.data())) {
                        m_shaderFaulted = true;
                        m_gpuEnabled = false;
                        m_modeValue = 0;
                        this->Modified();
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

void DeformationPolyDataMapper::ReplaceShaderPositionVC(
    std::map<vtkShader::Type, vtkShader *> shaders, vtkRenderer *ren, vtkActor *act) {
    if (!m_gpuEnabled || m_modeValue == 0) {
        vtkOpenGLPolyDataMapper::ReplaceShaderPositionVC(shaders, ren, act);
        return;
    }

    auto *vs = shaders[vtkShader::Vertex];
    if (!vs) {
        m_shaderFaulted = true;
        m_gpuEnabled = false;
        m_modeValue = 0;
        this->Modified();
        vtkOpenGLPolyDataMapper::ReplaceShaderPositionVC(shaders, ren, act);
        return;
    }

    vtkShaderProgram::Substitute(
        vs, "//VTK::PositionVC::Dec",
        "//VTK::PositionVC::Dec\n"
        "in vec3 aFosdSpan;\n"
        "in vec3 aFosdConstOffset;\n"
        "uniform samplerBuffer uFosdWeightTbo;\n"
        "uniform int uFosdMode;\n"
        "uniform float uFosdScale;\n"
        "uniform int uFosdDofCount;\n"
        "uniform float uFosdDofs[64];\n"
        "uniform int uFosdScalarField;\n"
        "uniform int uFosdValueMode;\n"
        "out float vFosdScalarVSOutput;\n");

    vtkShaderProgram::Substitute(
        vs, "//VTK::PositionVC::Impl",
        "//FOSD::PositionVC::Before\n"
        "//VTK::PositionVC::Impl\n");

    vtkOpenGLPolyDataMapper::ReplaceShaderPositionVC(shaders, ren, act);

    const std::string computePos =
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
        "if (uFosdMode == 1)\n"
        "  fosdVertexMC = vec4(vertexMC.xyz + uFosdScale * fosdAcc, vertexMC.w);\n"
        "vec3 fosdDispMm = fosdAcc;\n"
        "float fosdScalar = (uFosdScalarField == 0) ? fosdDispMm.x\n"
        "                 : (uFosdScalarField == 1) ? fosdDispMm.y\n"
        "                 : (uFosdScalarField == 2) ? fosdDispMm.z\n"
        "                                           : length(fosdDispMm);\n"
        "vFosdScalarVSOutput = (uFosdValueMode == 1) ? abs(fosdScalar) : fosdScalar;\n";

    if (!vtkShaderProgram::Substitute(vs, "//FOSD::PositionVC::Before", computePos)) {
        m_shaderFaulted = true;
        m_gpuEnabled = false;
        m_modeValue = 0;
        this->Modified();
        return;
    }

    // Rewrite VTK's MC->VC / MC->DC transforms to use fosdVertexMC (works for both normal and picking passes).
    vtkShaderProgram::Substitute(vs, "MCVCMatrix * vertexMC", "MCVCMatrix * fosdVertexMC", true);
    vtkShaderProgram::Substitute(vs, "MCDCMatrix * vertexMC", "MCDCMatrix * fosdVertexMC", true);
}

void DeformationPolyDataMapper::ReplaceShaderNormal(
    std::map<vtkShader::Type, vtkShader *> shaders, vtkRenderer *ren, vtkActor *act) {
    if (!m_gpuEnabled || m_modeValue == 0) {
        vtkOpenGLPolyDataMapper::ReplaceShaderNormal(shaders, ren, act);
        return;
    }

    auto *fs = shaders[vtkShader::Fragment];
    if (fs) {
        vtkShaderProgram::Substitute(
            fs, "//VTK::Normal::Dec",
            "//VTK::Normal::Dec\n"
            "uniform int uFosdMode;\n");
        vtkShaderProgram::Substitute(
            fs, "//VTK::Normal::Impl",
            "//VTK::Normal::Impl\n"
            "//FOSD::Normal::After\n");
    }

    vtkOpenGLPolyDataMapper::ReplaceShaderNormal(shaders, ren, act);

    if (fs) {
        const std::string src = fs->GetSource();
        if (src.find("vertexVCVSOutput") != std::string::npos &&
            src.find("normalVCVSOutput") != std::string::npos) {
            vtkShaderProgram::Substitute(
                fs, "//FOSD::Normal::After",
                "if (uFosdMode != 0) {\n"
                "  vec3 fosdDx = dFdx(vertexVCVSOutput.xyz);\n"
                "  vec3 fosdDy = dFdy(vertexVCVSOutput.xyz);\n"
                "  vec3 fosdN = cross(fosdDx, fosdDy);\n"
                "  float fosdNl = length(fosdN);\n"
                "  if (fosdNl > 1e-12) {\n"
                "    fosdN /= fosdNl;\n"
                "    if (!gl_FrontFacing) fosdN = -fosdN;\n"
                "    normalVCVSOutput = fosdN;\n"
                "  }\n"
                "}\n");
        } else {
            vtkShaderProgram::Substitute(fs, "//FOSD::Normal::After", "");
        }
    }
}

void DeformationPolyDataMapper::ReplaceShaderColor(
    std::map<vtkShader::Type, vtkShader *> shaders, vtkRenderer *ren, vtkActor *act) {
    if (!m_gpuEnabled || m_modeValue == 0) {
        vtkOpenGLPolyDataMapper::ReplaceShaderColor(shaders, ren, act);
        return;
    }

    auto *fs = shaders[vtkShader::Fragment];
    if (fs) {
        vtkShaderProgram::Substitute(
            fs, "//VTK::Color::Dec",
            "//VTK::Color::Dec\n"
            "uniform int uFosdColorEnabled;\n"
            "uniform float uFosdScalarMin;\n"
            "uniform float uFosdScalarMax;\n"
            "uniform sampler2D uFosdLutTex;\n"
            "in float vFosdScalarVSOutput;\n");
        vtkShaderProgram::Substitute(
            fs, "//VTK::Color::Impl",
            "//VTK::Color::Impl\n"
            "//FOSD::Color::After\n");
    }

    vtkOpenGLPolyDataMapper::ReplaceShaderColor(shaders, ren, act);

    if (fs) {
        const std::string src = fs->GetSource();
        if (src.find("diffuseColor") != std::string::npos) {
            const bool hasAmbient = src.find("ambientColor") != std::string::npos;
            const bool hasDiffIntensity = src.find("diffuseIntensity") != std::string::npos;
            const bool hasAmbIntensity = src.find("ambientIntensity") != std::string::npos;
            std::string colorCode =
                "if (uFosdColorEnabled == 1) {\n"
                "  float fosdSpan = uFosdScalarMax - uFosdScalarMin;\n"
                "  float fosdT = (fosdSpan < 1e-12) ? 0.0\n"
                "              : (isinf(fosdSpan) ? clamp((vFosdScalarVSOutput * 0.5 - uFosdScalarMin * 0.5) / (uFosdScalarMax * 0.5 - uFosdScalarMin * 0.5), 0.0, 1.0)\n"
                "                                 : clamp((vFosdScalarVSOutput - uFosdScalarMin) / fosdSpan, 0.0, 1.0));\n"
                "  float fosdU = (0.5 + fosdT * 255.0) / 256.0;\n"
                "  vec3 fosdRgb = texture(uFosdLutTex, vec2(fosdU, 0.5)).rgb;\n";
            colorCode += hasDiffIntensity ? "  diffuseColor = diffuseIntensity * fosdRgb;\n"
                                          : "  diffuseColor = fosdRgb;\n";
            if (hasAmbient) {
                colorCode += hasAmbIntensity ? "  ambientColor = ambientIntensity * fosdRgb;\n"
                                             : "  ambientColor = vec3(0.0);\n";
            }
            colorCode += "}\n";
            vtkShaderProgram::Substitute(fs, "//FOSD::Color::After", colorCode);
        } else {
            vtkShaderProgram::Substitute(fs, "//FOSD::Color::After", "");
        }
    }
}

void DeformationPolyDataMapper::SetMapperShaderParameters(vtkOpenGLHelper &cellBO,
                                                          vtkRenderer *ren, vtkActor *act) {
    vtkOpenGLPolyDataMapper::SetMapperShaderParameters(cellBO, ren, act);
    if (!m_gpuEnabled || m_modeValue == 0 || !cellBO.Program || !m_weightTexture)
        return;

    auto *prog = cellBO.Program;
    const bool picking = (ren && ren->GetSelector() != nullptr);
    if (prog->IsUniformUsed("uFosdWeightTbo"))
        prog->SetUniformi("uFosdWeightTbo", m_weightTexture->GetTextureUnit());
    if (prog->IsUniformUsed("uFosdMode"))
        prog->SetUniformi("uFosdMode", m_modeValue);
    if (prog->IsUniformUsed("uFosdScale"))
        prog->SetUniformf("uFosdScale", float(m_scale));

    const int count = std::min(64, int(m_dofs.size()));
    if (prog->IsUniformUsed("uFosdDofCount"))
        prog->SetUniformi("uFosdDofCount", count);
    if (count > 0) {
        std::vector<float> dofs(64, 0.0f);
        for (int i = 0; i < count; ++i)
            dofs[size_t(i)] = float(m_dofs[i]);
        // Always set array uniform without gating on IsUniformUsed("uFosdDofs"):
        // some OpenGL drivers index array uniforms as "uFosdDofs[0]".
        prog->SetUniform1fv("uFosdDofs", 64, dofs.data());
    }

    if (prog->IsUniformUsed("uFosdScalarField"))
        prog->SetUniformi("uFosdScalarField", m_scalarField);
    if (prog->IsUniformUsed("uFosdValueMode"))
        prog->SetUniformi("uFosdValueMode", m_scalarValueMode);
    if (prog->IsUniformUsed("uFosdColorEnabled"))
        prog->SetUniformi("uFosdColorEnabled", (!picking && m_scalarColorEnabled && m_lutTexture) ? 1 : 0);
    if (prog->IsUniformUsed("uFosdScalarMin"))
        prog->SetUniformf("uFosdScalarMin", float(m_scalarMinimum));
    if (prog->IsUniformUsed("uFosdScalarMax"))
        prog->SetUniformf("uFosdScalarMax", float(m_scalarMaximum));
    if (m_lutTexture && prog->IsUniformUsed("uFosdLutTex"))
        prog->SetUniformi("uFosdLutTex", m_lutTexture->GetTextureUnit());
}
} // namespace fosd::visualization
