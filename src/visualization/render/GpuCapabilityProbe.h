#pragma once
#include <QString>
class vtkRenderWindow;
namespace fosd::visualization {
enum class GpuAccelerationTier { CpuFallback = 0, Gl33Shader = 1, Gl43Compute = 2 };
struct GpuCapabilities {
    GpuAccelerationTier tier = GpuAccelerationTier::CpuFallback;
    int glMajor = 0;
    int glMinor = 0;
    QString vendor;
    QString renderer;
    QString version;
    int maxTextureBufferSize = 0;
    int maxVertexUniformComponents = 0;
    bool isSoftwareRenderer = false;
    QString fallbackReason;
};
class GpuCapabilityProbe final {
public:
    static GpuCapabilities probe(vtkRenderWindow *window);
};
}
