#include "GpuScalarReducer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include <vtkOpenGLRenderWindow.h>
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
uniform float uDofs[64]; uniform int uDofCount, uField, uValueMode, uMode, uVertexCount;
shared float sMin[256]; shared float sMax[256];
void main() {
  uint i = gl_GlobalInvocationID.x; float value = 0.0;
  if (i < uint(uVertexCount)) {
    vec3 acc = offsets[i].xyz; uvec2 span = spans[i];
    for (uint k = 0u; k < span.y; ++k) { vec4 w = weights[span.x + k]; uint d = uint(w.x + 0.5); if (d < uint(uDofCount)) acc += uDofs[d] * w.yzw; }
    vec3 disp = uMode == 2 ? vec3(0.0, 0.0, acc.z - offsets[i].w) : acc;
    value = uField == 0 ? disp.x : (uField == 1 ? disp.y : (uField == 2 ? disp.z : length(disp)));
    if (uValueMode == 1) value = abs(value);
  } else value = 0.0;
  sMin[gl_LocalInvocationID.x] = i < uint(uVertexCount) ? value : 3.402823466e+38;
  sMax[gl_LocalInvocationID.x] = i < uint(uVertexCount) ? value : -3.402823466e+38;
  barrier();
  for (uint stride = 128u; stride > 0u; stride >>= 1u) { if (gl_LocalInvocationID.x < stride) { sMin[gl_LocalInvocationID.x] = min(sMin[gl_LocalInvocationID.x], sMin[gl_LocalInvocationID.x + stride]); sMax[gl_LocalInvocationID.x] = max(sMax[gl_LocalInvocationID.x], sMax[gl_LocalInvocationID.x + stride]); } barrier(); }
  if (gl_LocalInvocationID.x == 0u) partial[gl_WorkGroupID.x] = vec2(sMin[0], sMax[0]);
}
)GLSL";
bool finitePair(double a, double b) { return std::isfinite(a) && std::isfinite(b); }
}

GpuScalarReducer::GpuScalarReducer() = default;
GpuScalarReducer::~GpuScalarReducer() { ReleaseGraphicsResources(nullptr); }

void GpuScalarReducer::ReleaseGraphicsResources(vtkWindow *) {
    if (m_program) { glDeleteProgram(m_program); m_program = 0; }
    const GLuint buffers[] = {m_spans, m_weights, m_offsets, m_partial};
    glDeleteBuffers(4, buffers);
    m_spans = m_weights = m_offsets = m_partial = 0;
    m_window = nullptr; m_vertexCount = 0; m_lastUsedCompute = false;
}

bool GpuScalarReducer::reduce(const core::CompiledDeformationModel &model,
                              const QVector<double> &dofs, ScalarField field,
                              ScalarValueMode valueMode, vtkRenderWindow *window,
                              GpuAccelerationTier tier, double &minimum,
                              double &maximum, QString *error) {
    m_lastUsedCompute = false;
    if (tier != GpuAccelerationTier::Gl43Compute || !window || field == ScalarField::Custom)
        return reduce(model, dofs, field, valueMode, minimum, maximum, error);
    auto *glWindow = vtkOpenGLRenderWindow::SafeDownCast(window);
    if (!glWindow || !glDispatchCompute || !glGetBufferSubData)
        return reduce(model, dofs, field, valueMode, minimum, maximum, error);
    if (!m_program) {
        const GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
        const GLchar *src = computeSource; glShaderSource(shader, 1, &src, nullptr); glCompileShader(shader);
        GLint ok = 0; glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) { glDeleteShader(shader); return reduce(model, dofs, field, valueMode, minimum, maximum, error); }
        m_program = glCreateProgram(); glAttachShader(m_program, shader); glLinkProgram(m_program); glDeleteShader(shader);
        glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
        if (!ok) { glDeleteProgram(m_program); m_program = 0; return reduce(model, dofs, field, valueMode, minimum, maximum, error); }
    }
    const bool changed = m_window != window || m_modelRevision != model.modelRevision ||
        m_configurationRevision != model.configurationRevision || m_algorithmId != model.algorithmId ||
        m_vertexCount != model.vertexCount;
    if (changed) {
        ReleaseGraphicsResources(nullptr);
        m_window = window; m_modelRevision = model.modelRevision; m_configurationRevision = model.configurationRevision;
        m_algorithmId = model.algorithmId; m_vertexCount = model.vertexCount;
        std::vector<unsigned int> spans; spans.reserve(model.spans.size() * 2);
        for (const auto &s : model.spans) { spans.push_back(s.offset); spans.push_back(s.count); }
        const auto packed = model.packGpuWeights();
        std::vector<float> offsets; offsets.reserve(model.vertexCount * 4);
        for (const auto &o : model.constOffset) { offsets.push_back(float(o[0])); offsets.push_back(float(o[1])); offsets.push_back(float(o[2])); offsets.push_back(0.0f); }
        const size_t groups = (model.vertexCount + 255u) / 256u;
        glGenBuffers(1, &m_spans); glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_spans); glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(spans.size() * sizeof(unsigned int)), spans.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &m_weights); glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_weights); glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(packed.size() * sizeof(core::GpuWeightEntry)), packed.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &m_offsets); glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_offsets); glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(offsets.size() * sizeof(float)), offsets.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &m_partial); glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_partial); glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(groups * sizeof(float) * 2), nullptr, GL_DYNAMIC_READ);
    }
    const size_t groups = (model.vertexCount + 255u) / 256u;
    glUseProgram(m_program); glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_spans); glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_weights); glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_offsets); glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_partial);
    const GLint locDofs = glGetUniformLocation(m_program, "uDofs"); std::vector<float> fd(64, 0.0f); for (int i = 0; i < std::min(64, int(dofs.size())); ++i) fd[size_t(i)] = float(dofs[i]); if (locDofs >= 0) glUniform1fv(locDofs, 64, fd.data());
    auto setI = [&](const char *name, int value) { GLint loc = glGetUniformLocation(m_program, name); if (loc >= 0) glUniform1i(loc, value); };
    setI("uDofCount", dofs.size()); setI("uField", int(field)); setI("uValueMode", int(valueMode)); setI("uMode", 1); setI("uVertexCount", int(model.vertexCount));
    glDispatchCompute(GLuint(groups), 1, 1); glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    std::vector<float> partial(groups * 2); glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_partial); glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, GLsizeiptr(partial.size() * sizeof(float)), partial.data());
    minimum = std::numeric_limits<double>::infinity(); maximum = -std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < groups; ++i) { minimum = std::min(minimum, double(partial[i * 2])); maximum = std::max(maximum, double(partial[i * 2 + 1])); }
    glUseProgram(0);
    if (!finitePair(minimum, maximum)) return reduce(model, dofs, field, valueMode, minimum, maximum, error);
    m_lastUsedCompute = true; return true;
}
bool GpuScalarReducer::reduce(const core::CompiledDeformationModel &model,
                              const QVector<double> &dofs, ScalarField field,
                              ScalarValueMode valueMode, double &minimum,
                              double &maximum, QString *error) {
    if (error)
        error->clear();
    if (field == ScalarField::Custom || model.vertexCount == 0 || dofs.isEmpty()) {
        if (error) *error = QStringLiteral("GPU scalar reduction requires a compiled numeric field");
        return false;
    }
    std::vector<double> flat;
    const std::vector<double> values(dofs.cbegin(), dofs.cend());
    if (!model.evaluateAllMm(values.data(), values.size(), flat)) {
        if (error) *error = QStringLiteral("Compiled deformation evaluation failed");
        return false;
    }
    minimum = std::numeric_limits<double>::infinity();
    maximum = -std::numeric_limits<double>::infinity();
    for (uint32_t i = 0; i < model.vertexCount; ++i) {
        const double x = flat[size_t(i) * 3], y = flat[size_t(i) * 3 + 1], z = flat[size_t(i) * 3 + 2];
        double value = field == ScalarField::DisplacementX ? x : field == ScalarField::DisplacementY ? y :
                       field == ScalarField::DisplacementZ ? z : std::hypot(std::hypot(x, y), z);
        if (valueMode == ScalarValueMode::Absolute)
            value = std::abs(value);
        if (!std::isfinite(value)) {
            if (error) *error = QStringLiteral("Nonfinite scalar reduction result");
            return false;
        }
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
    }
    return std::isfinite(minimum) && std::isfinite(maximum);
}
}
