#pragma once
#include "core/models/DeformationWeights.h"
#include <vtkOpenGLPolyDataMapper.h>
#include <vtkSmartPointer.h>
#include <QVector>
#include <array>
class vtkRenderWindow;
class vtkPolyData;
class vtkOpenGLBufferObject;
class vtkTextureObject;
class vtkOpenGLRenderWindow;
namespace fosd::visualization {
class DeformationPolyDataMapper final : public vtkOpenGLPolyDataMapper {
public:
    static DeformationPolyDataMapper *New();
    vtkTypeMacro(DeformationPolyDataMapper, vtkOpenGLPolyDataMapper);
    void SetCompiledModel(core::CompiledDeformationModelPtr model);
    void SetDofs(const QVector<double> &dofs);
    void SetDeformationScale(double scale);
    void SetGeometryMode(core::GeometrySource mode);
    void SetDeformationMode(int mode) { m_modeValue = mode; }
    void SetGpuEnabled(bool enabled);
    void AttachPointAttributes(vtkPolyData *mesh);
    bool GetGpuEnabled() const { return m_gpuEnabled; }
    bool GetShaderFaulted() const { return m_shaderFaulted; }
    void ReleaseGraphicsResources(vtkWindow *window) override;
    void RenderPieceStart(vtkRenderer *ren, vtkActor *act) override;
    void RenderPieceFinish(vtkRenderer *ren, vtkActor *act) override;
protected:
    DeformationPolyDataMapper();
    ~DeformationPolyDataMapper() override;
    void ReplaceShaderValues(std::map<vtkShader::Type, vtkShader *> shaders,
                             vtkRenderer *ren, vtkActor *act) override;
    void SetMapperShaderParameters(vtkOpenGLHelper &cellBO, vtkRenderer *ren,
                                   vtkActor *act) override;
private:
    core::CompiledDeformationModelPtr m_model;
    QVector<double> m_dofs;
    double m_scale = 1.0;
    core::GeometrySource m_mode = core::GeometrySource::Displacement;
    bool m_gpuEnabled = false;
    bool m_shaderFaulted = false;
    bool m_tboDirty = true;
    int m_modeValue = 0;
    vtkSmartPointer<vtkOpenGLBufferObject> m_weightBuffer;
    vtkSmartPointer<vtkTextureObject> m_weightTexture;
    const void *m_attributeModel = nullptr;
    vtkOpenGLRenderWindow *m_contextWindow = nullptr;
};
}
