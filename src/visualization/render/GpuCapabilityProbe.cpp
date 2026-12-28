#include "GpuCapabilityProbe.h"
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkOpenGLRenderWindow.h>
#include <vtkRenderWindow.h>
#include <vtk_glad.h>
#include <QByteArray>
#include <QDebug>

namespace fosd::visualization {
namespace {
bool software(const QString &text) {
    const QString lower = text.toLower();
    for (const QString &needle : {QStringLiteral("microsoft basic render driver"),
                                  QStringLiteral("gdi generic"), QStringLiteral("llvmpipe"),
                                  QStringLiteral("softpipe"), QStringLiteral("swiftshader")})
        if (lower.contains(needle)) return true;
    return false;
}
GpuAccelerationTier forced(const QByteArray &value, bool &known) {
    known = true;
    if (value.compare("cpu", Qt::CaseInsensitive) == 0) return GpuAccelerationTier::CpuFallback;
    if (value.compare("gl33", Qt::CaseInsensitive) == 0) return GpuAccelerationTier::Gl33Shader;
    if (value.compare("gl43", Qt::CaseInsensitive) == 0) return GpuAccelerationTier::Gl43Compute;
    known = false;
    return GpuAccelerationTier::CpuFallback;
}
}
GpuCapabilities GpuCapabilityProbe::probe(vtkRenderWindow *window) {
    GpuCapabilities result;
    const QByteArray forcedTier = qgetenv("FOSD_FORCE_GPU_TIER");
    bool hasForced = false;
    const auto requested = forced(forcedTier, hasForced);
    if (hasForced && requested == GpuAccelerationTier::CpuFallback) {
        result.fallbackReason = QStringLiteral("Forced by FOSD_FORCE_GPU_TIER=cpu");
        return result;
    }
    auto *glWindow = vtkOpenGLRenderWindow::SafeDownCast(window);
    if (!glWindow) {
        result.fallbackReason = QStringLiteral("Render window is not an OpenGL window");
        return result;
    }
    auto *genericWindow = vtkGenericOpenGLRenderWindow::SafeDownCast(glWindow);
    if (genericWindow) {
        if (!genericWindow->GetReadyForRendering()) {
            result.fallbackReason = QStringLiteral("OpenGL context is not ready yet");
            return result;
        }
    } else if (!glWindow->GetGenericContext()) {
        glWindow->Initialize();
    }
    glWindow->MakeCurrent();
    if (!glWindow->IsCurrent() || !glGetString || !glGetIntegerv) {
        result.fallbackReason = QStringLiteral("OpenGL context is not ready yet");
        return result;
    }
    GLint glMajor = 0;
    GLint glMinor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &glMajor);
    glGetIntegerv(GL_MINOR_VERSION, &glMinor);
    if (glMajor > 0) {
        result.glMajor = glMajor;
        result.glMinor = glMinor;
    } else {
        glWindow->GetOpenGLVersion(result.glMajor, result.glMinor);
    }
    const auto *vendor = reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    const auto *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    const auto *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    result.vendor = QString::fromUtf8(vendor ? vendor : "");
    result.renderer = QString::fromUtf8(renderer ? renderer : "");
    result.version = QString::fromUtf8(version ? version : "");
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &result.maxTextureBufferSize);
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &result.maxVertexUniformComponents);
    result.isSoftwareRenderer = software(result.vendor + QLatin1Char(' ') + result.renderer +
                                         QLatin1Char(' ') + result.version);
    if (result.isSoftwareRenderer) {
        result.fallbackReason = QStringLiteral("Software OpenGL renderer is blacklisted");
    } else if (qEnvironmentVariableIsSet("FOSD_FORCE_SHADER_FAIL")) {
        result.fallbackReason = QStringLiteral("Forced shader failure");
    } else if (hasForced) {
        result.tier = requested;
    } else if (result.glMajor > 4 || (result.glMajor == 4 && result.glMinor >= 3)) {
        result.tier = GpuAccelerationTier::Gl43Compute;
    } else if (result.glMajor > 3 || (result.glMajor == 3 && result.glMinor >= 3)) {
        result.tier = result.maxTextureBufferSize >= 65536 &&
                result.maxVertexUniformComponents >= 256
            ? GpuAccelerationTier::Gl33Shader : GpuAccelerationTier::CpuFallback;
        if (result.tier == GpuAccelerationTier::CpuFallback)
            result.fallbackReason = QStringLiteral("OpenGL limits are below shader requirements");
    } else {
        result.fallbackReason = QStringLiteral("OpenGL 3.3 is required");
    }
    qInfo().noquote() << QStringLiteral("FOSD GPU probe tier=%1 GL=%2.%3 vendor=%4 renderer=%5 reason=%6")
                             .arg(int(result.tier)).arg(result.glMajor).arg(result.glMinor)
                             .arg(result.vendor, result.renderer, result.fallbackReason);
    return result;
}
}
