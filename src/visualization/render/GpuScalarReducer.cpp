#include "GpuScalarReducer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkOpenGLRenderWindow.h>
#include <vtkPolyData.h>
#include <vtkWindow.h>
#include <vtk_glad.h>

namespace fosd::visualization {
namespace {
const char *computeSource = R"GLSL(#version 430 core
layout(local_size_x = 256) in;
layout(std430, binding = 0) readonly buffer SpanBuffer { uvec2 spans[]; };
layout(std430, binding = 1) readonly buffer WeightBuffer { vec4 weights[]; };
layout(std430, binding = 2) readonly buffer OffsetBuffer { vec4 offsets[]; };
layout(std430, binding = 3) writeonly buffer PartialBuffer { vec2 partial[]; };
uniform float uDofs[64];
uniform int uDofCount;
uniform int uField;
uniform int uValueMode;
uniform int uMode;
uniform int uVertexCount;
shared float sMin[256];
shared float sMax[256];
void main() {
    uint i = gl_GlobalInvocationID.x;
    float value = 0.0;
    if (i < uint(uVertexCount)) {
        vec3 acc = offsets[i].xyz;
        uvec2 span = spans[i];
        for (uint k = 0u; k < span.y; ++k) {
            vec4 w = weights[span.x + k];
            uint d = uint(w.x + 0.5);
            if (d < uint(uDofCount) && d < 64u)
                acc += uDofs[d] * w.yzw;
        }
        vec3 disp = (uMode == 2) ? vec3(0.0, 0.0, acc.z - offsets[i].w) : acc;
        if (uField == 0) value = disp.x;
        else if (uField == 1) value = disp.y;
        else if (uField == 2) value = disp.z;
        else value = length(disp);
        if (uValueMode == 1) value = abs(value);
    }
    sMin[gl_LocalInvocationID.x] = (i < uint(uVertexCount)) ? value : 3.402823466e+38;
    sMax[gl_LocalInvocationID.x] = (i < uint(uVertexCount)) ? value : -3.402823466e+38;
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1u) {
        if (gl_LocalInvocationID.x < stride) {
            sMin[gl_LocalInvocationID.x] = min(sMin[gl_LocalInvocationID.x], sMin[gl_LocalInvocationID.x + stride]);
            sMax[gl_LocalInvocationID.x] = max(sMax[gl_LocalInvocationID.x], sMax[gl_LocalInvocationID.x + stride]);
        }
        barrier();
    }
    if (gl_LocalInvocationID.x == 0u)
        partial[gl_WorkGroupID.x] = vec2(sMin[0], sMax[0]);
}
)GLSL";

bool finitePair(double a, double b) {
    return std::isfinite(a) && std::isfinite(b);
}

bool makeContextCurrent(vtkRenderWindow *window) {
    auto *glWindow = vtkOpenGLRenderWindow::SafeDownCast(window);
    if (!glWindow)
        return false;
    if (auto *genericWindow = vtkGenericOpenGLRenderWindow::SafeDownCast(glWindow)) {
        if (!genericWindow->GetReadyForRendering())
            return false;
    } else if (!glWindow->GetGenericContext()) {
        return false;
    }
    glWindow->MakeCurrent();
    return glWindow->IsCurrent();
}
} // namespace

GpuScalarReducer::GpuScalarReducer() = default;

GpuScalarReducer::~GpuScalarReducer() {
    // Only touch OpenGL handles if the owning context is still live and current.
    if (m_window && makeContextCurrent(m_window))
        ReleaseGraphicsResources(m_window);
}

void GpuScalarReducer::releaseBuffers() {
    const GLuint buffers[] = {m_spans, m_weights, m_offsets, m_partial};
    if (glDeleteBuffers && (m_spans || m_weights || m_offsets || m_partial))
        glDeleteBuffers(4, buffers);
    m_spans = m_weights = m_offsets = m_partial = 0;
    m_vertexCount = 0;
}

void GpuScalarReducer::ReleaseGraphicsResources(vtkWindow *window) {
    vtkRenderWindow *target = window ? vtkRenderWindow::SafeDownCast(window) : m_window;
    if (target && makeContextCurrent(target)) {
        if (m_program && glDeleteProgram) {
            glDeleteProgram(m_program);
        }
        releaseBuffers();
    }
    m_program = 0;
    m_spans = m_weights = m_offsets = m_partial = 0;
    m_window = nullptr;
    m_vertexCount = 0;
    m_lastUsedCompute = false;
}

bool GpuScalarReducer::reduce(const core::CompiledDeformationModel &model,
                              const QVector<double> &dofs, ScalarField field,
                              ScalarValueMode valueMode, vtkRenderWindow *window,
                              GpuAccelerationTier tier, double &minimum,
                              double &maximum, QString *error,
                              vtkPolyData *originalMesh) {
    m_lastUsedCompute = false;
    if (tier != GpuAccelerationTier::Gl43Compute || !window || field == ScalarField::Custom ||
        model.vertexCount == 0 || dofs.isEmpty())
        return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);

    if (!makeContextCurrent(window))
        return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);
    if (!glDispatchCompute || !glGetBufferSubData || !glBindBufferBase || !glMemoryBarrier)
        return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);

    // Clear pre-existing GL errors so we only detect failures from our dispatch.
    while (glGetError() != GL_NO_ERROR) {}

    if (m_window && m_window != window)
        ReleaseGraphicsResources(m_window);

    if (!m_program) {
        const GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
        const GLchar *src = computeSource;
        glShaderSource(shader, 1, &src, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glDeleteShader(shader);
            return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);
        }
        m_program = glCreateProgram();
        glAttachShader(m_program, shader);
        glLinkProgram(m_program);
        glDeleteShader(shader);
        glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(m_program);
            m_program = 0;
            return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);
        }
    }

    const bool changed = m_window != window || m_modelRevision != model.modelRevision ||
                         m_configurationRevision != model.configurationRevision ||
                         m_algorithmId != model.algorithmId || m_vertexCount != model.vertexCount ||
                         !m_spans || !m_weights || !m_offsets || !m_partial;
    if (changed) {
        releaseBuffers();
        m_window = window;
        m_modelRevision = model.modelRevision;
        m_configurationRevision = model.configurationRevision;
        m_algorithmId = model.algorithmId;
        m_vertexCount = model.vertexCount;

        std::vector<unsigned int> spans;
        spans.reserve(model.spans.size() * 2);
        for (const auto &s : model.spans) {
            spans.push_back(s.offset);
            spans.push_back(s.count);
        }
        auto packed = model.packGpuWeights();
        if (packed.empty())
            packed.push_back({0.0f, 0.0f, 0.0f, 0.0f});

        const bool hasOrigZ = originalMesh &&
                              originalMesh->GetNumberOfPoints() == vtkIdType(model.vertexCount);
        std::vector<float> offsets;
        offsets.reserve(model.vertexCount * 4);
        for (uint32_t i = 0; i < model.vertexCount; ++i) {
            const auto &o = model.constOffset[size_t(i)];
            float origZ = 0.0f;
            if (hasOrigZ) {
                double pt[3];
                originalMesh->GetPoint(vtkIdType(i), pt);
                origZ = float(pt[2]);
            }
            offsets.push_back(float(o[0]));
            offsets.push_back(float(o[1]));
            offsets.push_back(float(o[2]));
            offsets.push_back(origZ);
        }

        const size_t groups = (model.vertexCount + 255u) / 256u;
        glGenBuffers(1, &m_spans);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_spans);
        glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(spans.size() * sizeof(unsigned int)),
                     spans.data(), GL_STATIC_DRAW);

        glGenBuffers(1, &m_weights);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_weights);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     GLsizeiptr(packed.size() * sizeof(core::GpuWeightEntry)), packed.data(),
                     GL_STATIC_DRAW);

        glGenBuffers(1, &m_offsets);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_offsets);
        glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(offsets.size() * sizeof(float)),
                     offsets.data(), GL_STATIC_DRAW);

        glGenBuffers(1, &m_partial);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_partial);
        glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(groups * sizeof(float) * 2), nullptr,
                     GL_DYNAMIC_READ);
    }

    const size_t groups = (model.vertexCount + 255u) / 256u;
    glUseProgram(m_program);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_spans);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_weights);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_offsets);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_partial);

    const GLint locDofs = glGetUniformLocation(m_program, "uDofs");
    std::vector<float> fd(64, 0.0f);
    const int dofCount = std::min(64, int(dofs.size()));
    for (int i = 0; i < dofCount; ++i)
        fd[size_t(i)] = float(dofs[i]);
    if (locDofs >= 0)
        glUniform1fv(locDofs, 64, fd.data());

    auto setI = [&](const char *name, int value) {
        const GLint loc = glGetUniformLocation(m_program, name);
        if (loc >= 0)
            glUniform1i(loc, value);
    };
    const int mode = model.geometrySource == core::GeometrySource::SurfacePositions ? 2 : 1;
    setI("uDofCount", dofCount);
    setI("uField", int(field));
    setI("uValueMode", valueMode == ScalarValueMode::Absolute ? 1 : 0);
    setI("uMode", mode);
    setI("uVertexCount", int(model.vertexCount));

    glDispatchCompute(GLuint(groups), 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);

    std::vector<float> partial(groups * 2, 0.0f);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_partial);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                       GLsizeiptr(partial.size() * sizeof(float)), partial.data());

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glUseProgram(0);

    const GLenum glErr = glGetError();
    if (glErr != GL_NO_ERROR)
        return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);

    minimum = std::numeric_limits<double>::infinity();
    maximum = -std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < groups; ++i) {
        minimum = std::min(minimum, double(partial[i * 2]));
        maximum = std::max(maximum, double(partial[i * 2 + 1]));
    }
    if (!finitePair(minimum, maximum))
        return reduce(model, dofs, field, valueMode, minimum, maximum, error, originalMesh);

    m_lastUsedCompute = true;
    return true;
}

bool GpuScalarReducer::reduce(const core::CompiledDeformationModel &model,
                              const QVector<double> &dofs, ScalarField field,
                              ScalarValueMode valueMode, double &minimum,
                              double &maximum, QString *error,
                              vtkPolyData *originalMesh) {
    if (error)
        error->clear();
    if (field == ScalarField::Custom || model.vertexCount == 0 || dofs.isEmpty()) {
        if (error)
            *error = QStringLiteral("GPU scalar reduction requires a compiled numeric field");
        return false;
    }
    std::vector<double> flat;
    const std::vector<double> values(dofs.cbegin(), dofs.cend());
    if (!model.evaluateAllMm(values.data(), values.size(), flat)) {
        if (error)
            *error = QStringLiteral("Compiled deformation evaluation failed");
        return false;
    }
    const bool isSurface = model.geometrySource == core::GeometrySource::SurfacePositions;
    const bool hasOrigZ = isSurface && originalMesh &&
                          originalMesh->GetNumberOfPoints() == vtkIdType(model.vertexCount);
    minimum = std::numeric_limits<double>::infinity();
    maximum = -std::numeric_limits<double>::infinity();
    for (uint32_t i = 0; i < model.vertexCount; ++i) {
        double x = flat[size_t(i) * 3];
        double y = flat[size_t(i) * 3 + 1];
        double z = flat[size_t(i) * 3 + 2];
        if (isSurface) {
            double origZ = 0.0;
            if (hasOrigZ) {
                double pt[3];
                originalMesh->GetPoint(vtkIdType(i), pt);
                origZ = pt[2];
            }
            x = 0.0;
            y = 0.0;
            z = z - origZ;
        }
        double value = field == ScalarField::DisplacementX ? x
                     : field == ScalarField::DisplacementY ? y
                     : field == ScalarField::DisplacementZ ? z
                                                           : std::hypot(std::hypot(x, y), z);
        if (valueMode == ScalarValueMode::Absolute)
            value = std::abs(value);
        if (!std::isfinite(value)) {
            if (error)
                *error = QStringLiteral("Nonfinite scalar reduction result");
            return false;
        }
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
    }
    return std::isfinite(minimum) && std::isfinite(maximum);
}
} // namespace fosd::visualization
