#include "GpuScalarReducer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include <vtkGenericOpenGLRenderWindow.h>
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
layout(std430, binding = 3) writeonly buffer PartialBuffer { float partial[]; };
uniform float uDofs[64];
uniform int uDofCount;
uniform int uField;
uniform uint uVertexCount;
shared vec4 sMin[256];
shared vec4 sMax[256];
shared float sAbs[256];
void main() {
    uint i = gl_GlobalInvocationID.x;
    uint lane = gl_LocalInvocationID.x;
    float inf = uintBitsToFloat(0x7f800000u);
    sMin[lane] = vec4(inf);
    sMax[lane] = vec4(-inf);
    sAbs[lane] = inf;
    if (i < uVertexCount) {
        vec3 acc = offsets[i].xyz;
        uvec2 span = spans[i];
        for (uint k = 0u; k < span.y; ++k) {
            vec4 w = weights[span.x + k];
            uint d = uint(w.x + 0.5);
            if (d < uint(uDofCount))
                acc += uDofs[d] * w.yzw;
        }
        vec4 v = vec4(acc, length(acc));
        // Preserve invalid samples through min/max so the host can retry in double.
        if (any(isnan(v)) || any(isinf(v)))
            v = vec4(inf);
        sMin[lane] = v;
        sMax[lane] = v;
        sAbs[lane] = abs(v[uField]);
    }
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1u) {
        if (lane < stride) {
            sMin[lane] = min(sMin[lane], sMin[lane + stride]);
            sMax[lane] = max(sMax[lane], sMax[lane + stride]);
            sAbs[lane] = min(sAbs[lane], sAbs[lane + stride]);
        }
        barrier();
    }
    if (lane == 0u) {
        uint base = gl_WorkGroupID.x * 9u;
        for (uint j = 0u; j < 4u; ++j) {
            partial[base + j] = sMin[0][j];
            partial[base + 4u + j] = sMax[0][j];
        }
        partial[base + 8u] = sAbs[0];
    }
}
)GLSL";

bool sameEntry(const core::WeightEntry &a, const core::WeightEntry &b) {
    return a.dofIndex == b.dofIndex && a.wx == b.wx && a.wy == b.wy && a.wz == b.wz;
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
    m_modelUid = 0;
    m_entryCount = 0;
    m_spanCount = 0;
    m_offsetCount = 0;
    m_first = {};
    m_last = {};
    m_firstOffset = {};
    m_lastOffset = {};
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
                              core::DeformationStatisticsPtr *outStats) {
    m_lastUsedCompute = false;
    if (outStats)
        outStats->reset();
    if (error)
        error->clear();
    auto fallback = [&] {
        return reduce(model, dofs, field, valueMode, minimum, maximum, error, outStats);
    };
    if (tier != GpuAccelerationTier::Gl43Compute || !window || unsigned(field) > 3 ||
        !model.vertexCount || dofs.isEmpty() || size_t(dofs.size()) != model.dofCount ||
        model.dofCount > 64 || model.spans.size() != model.vertexCount ||
        model.constOffset.size() != model.vertexCount)
        return fallback();
    for (double d : dofs)
        if (!std::isfinite(float(d)))
            return fallback();
    if (m_window && m_window != window)
        ReleaseGraphicsResources(m_window);
    if (!makeContextCurrent(window) || !glDispatchCompute || !glGetBufferSubData ||
        !glBindBufferBase || !glMemoryBarrier)
        return fallback();
    while (glGetError() != GL_NO_ERROR) {}

    if (!m_program) {
        const GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
        const GLchar *src = computeSource;
        glShaderSource(shader, 1, &src, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glDeleteShader(shader);
            return fallback();
        }
        m_program = glCreateProgram();
        glAttachShader(m_program, shader);
        glLinkProgram(m_program);
        glDeleteShader(shader);
        glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(m_program);
            m_program = 0;
            return fallback();
        }
    }

    const bool changed = m_window != window || m_modelRevision != model.modelRevision ||
                         m_configurationRevision != model.configurationRevision ||
                         m_algorithmId != model.algorithmId || m_vertexCount != model.vertexCount ||
                         model.modelUid == 0 || m_modelUid != model.modelUid ||
                         m_entryCount != model.entries.size() ||
                         m_spanCount != model.spans.size() ||
                         m_offsetCount != model.constOffset.size() ||
                         (!model.entries.empty() && (!sameEntry(m_first, model.entries.front()) ||
                                                    !sameEntry(m_last, model.entries.back()))) ||
                         (!model.constOffset.empty() && (m_firstOffset != model.constOffset.front() ||
                                                         m_lastOffset != model.constOffset.back())) ||
                         !m_spans || !m_weights || !m_offsets || !m_partial;
    if (changed) {
        releaseBuffers();
        m_window = window;
        m_modelRevision = model.modelRevision;
        m_configurationRevision = model.configurationRevision;
        m_algorithmId = model.algorithmId;
        m_vertexCount = model.vertexCount;
        m_modelUid = model.modelUid;
        m_entryCount = model.entries.size();
        m_spanCount = model.spans.size();
        m_offsetCount = model.constOffset.size();
        if (m_entryCount) {
            m_first = model.entries.front();
            m_last = model.entries.back();
        }
        if (m_offsetCount) {
            m_firstOffset = model.constOffset.front();
            m_lastOffset = model.constOffset.back();
        }

        std::vector<unsigned int> spans;
        spans.reserve(model.spans.size() * 2);
        for (const auto &s : model.spans) {
            if (s.offset > m_entryCount || s.count > m_entryCount - s.offset)
                return fallback();
            spans.push_back(s.offset);
            spans.push_back(s.count);
        }
        for (const auto &entry : model.entries)
            if (entry.dofIndex >= model.dofCount)
                return fallback();
        auto packed = model.packGpuWeights();
        if (packed.empty())
            packed.push_back({0.0f, 0.0f, 0.0f, 0.0f});

        std::vector<float> offsets;
        offsets.reserve(size_t(model.vertexCount) * 4);
        for (const auto &o : model.constOffset)
            offsets.insert(offsets.end(), {float(o[0]), float(o[1]), float(o[2]), 0.0f});

        const size_t groups = (size_t(model.vertexCount) + 255u) / 256u;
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
        glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(groups * sizeof(float) * 9), nullptr,
                     GL_DYNAMIC_READ);
        if (glGetError() != GL_NO_ERROR) {
            releaseBuffers();
            return fallback();
        }
    }

    const size_t groups = (size_t(model.vertexCount) + 255u) / 256u;
    GLint previousProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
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
    setI("uDofCount", dofCount);
    setI("uField", int(field));
    if (const GLint locCount = glGetUniformLocation(m_program, "uVertexCount"); locCount >= 0) {
        if (glUniform1ui)
            glUniform1ui(locCount, GLuint(model.vertexCount));
        else
            return fallback();
    }

    glDispatchCompute(GLuint(groups), 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);

    std::vector<float> partial(groups * 9, 0.0f);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_partial);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                       GLsizeiptr(partial.size() * sizeof(float)), partial.data());

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glUseProgram(GLuint(previousProgram));

    if (glGetError() != GL_NO_ERROR) {
        releaseBuffers();
        return fallback();
    }

    const double inf = std::numeric_limits<double>::infinity();
    auto stats = std::make_shared<core::DeformationStatistics>();
    stats->precision = core::StatPrecision::Float;
    stats->modelRevision = model.modelRevision;
    stats->configurationRevision = model.configurationRevision;
    stats->minMm.fill(inf);
    stats->maxMm.fill(-inf);
    stats->minMagnitudeMm = inf;
    stats->maxMagnitudeMm = -inf;
    double exactMinAbs = inf;
    for (size_t i = 0; i < groups; ++i) {
        const float *p = partial.data() + i * 9;
        for (int j = 0; j < 9; ++j)
            if (!std::isfinite(p[j]))
                return fallback();
        for (int axis = 0; axis < 3; ++axis) {
            stats->minMm[axis] = std::min(stats->minMm[axis], double(p[axis]));
            stats->maxMm[axis] = std::max(stats->maxMm[axis], double(p[4 + axis]));
        }
        stats->minMagnitudeMm = std::min(stats->minMagnitudeMm, double(p[3]));
        stats->maxMagnitudeMm = std::max(stats->maxMagnitudeMm, double(p[7]));
        exactMinAbs = std::min(exactMinAbs, double(p[8]));
    }
    for (int a = 0; a < 3; ++a)
        stats->maxAbsMm[a] = std::max(std::abs(stats->minMm[a]), std::abs(stats->maxMm[a]));
    stats->valid = true;
    const bool absolute = valueMode == ScalarValueMode::Absolute;
    if (!stats->rangeForField(int(field), absolute, minimum, maximum))
        return fallback();
    if (absolute)
        minimum = exactMinAbs;
    if (outStats)
        *outStats = stats;
    m_lastUsedCompute = true;
    return true;
}

bool GpuScalarReducer::reduce(const core::CompiledDeformationModel &model,
                              const QVector<double> &dofs, ScalarField field,
                              ScalarValueMode valueMode, double &minimum,
                              double &maximum, QString *error,
                              core::DeformationStatisticsPtr *outStats) {
    if (error)
        error->clear();
    if (outStats)
        outStats->reset();
    auto fail = [&] {
        if (error)
            *error = QStringLiteral("Compiled deformation reduction failed");
        return false;
    };
    if (unsigned(field) > 3 || !model.vertexCount || dofs.isEmpty() ||
        size_t(dofs.size()) != model.dofCount || model.spans.size() != model.vertexCount ||
        model.constOffset.size() != model.vertexCount)
        return fail();

    auto stats = std::make_shared<core::DeformationStatistics>();
    const bool absoluteAxis = valueMode == ScalarValueMode::Absolute && field != ScalarField::Magnitude;
    double exactMinAbs = std::numeric_limits<double>::infinity();
    if (absoluteAxis) {
        for (double d : dofs)
            if (!std::isfinite(d))
                return fail();
        core::detail::DisplacementExtrema extrema;
        for (size_t i = 0; i < model.vertexCount; ++i) {
            const auto span = model.spans[i];
            if (span.offset > model.entries.size() || span.count > model.entries.size() - span.offset)
                return fail();
            auto mm = model.constOffset[i];
            for (size_t j = span.offset, end = j + span.count; j < end; ++j) {
                const auto &w = model.entries[j];
                if (w.dofIndex >= model.dofCount)
                    return fail();
                const double d = dofs[w.dofIndex];
                mm[0] += w.wx * d;
                mm[1] += w.wy * d;
                mm[2] += w.wz * d;
            }
            if (!extrema.add(mm.data()))
                return fail();
            exactMinAbs = std::min(exactMinAbs, std::abs(mm[size_t(field)]));
        }
        if (!extrema.finish(*stats, model.modelRevision, model.configurationRevision))
            return fail();
    } else if (!model.reduceStatisticsMm(dofs.constData(), dofs.size(), *stats)) {
        return fail();
    }
    if (!stats->rangeForField(int(field), absoluteAxis, minimum, maximum))
        return fail();
    if (absoluteAxis)
        minimum = exactMinAbs;
    if (outStats)
        *outStats = stats;
    return true;
}
} // namespace fosd::visualization
