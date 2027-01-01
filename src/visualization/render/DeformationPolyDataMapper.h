#pragma once
#include "core/models/DeformationWeights.h"
#include <vtkOpenGLPolyDataMapper.h>
#include <vtkSmartPointer.h>
#include <QVector>
#include <algorithm>
#include <array>
class vtkRenderWindow;
class vtkPolyData;
class vtkOpenGLBufferObject;
class vtkTextureObject;
class vtkOpenGLRenderWindow;
class vtkLookupTable;

namespace fosd::visualization {
class DeformationPolyDataMapper final : public vtkOpenGLPolyDataMapper {
public:
    static DeformationPolyDataMapper *New();
    vtkTypeMacro(DeformationPolyDataMapper, vtkOpenGLPolyDataMapper);

    void SetCompiledModel(core::CompiledDeformationModelPtr model);
    void SetDofs(const QVector<double> &dofs);
    void SetDeformationScale(double scale);
    void SetDeformationMode(int mode) {
        const int next = mode == 1 ? 1 : 0;
        if (m_modeValue != next) {
            m_modeValue = next;
            this->Modified();
        }
    }
    void SetGpuEnabled(bool enabled);
    void AttachPointAttributes(vtkPolyData *mesh);
    void SetScalarColorEnabled(bool enabled);
    void SetScalarField(int field);
    void SetScalarValueMode(int mode);
    void SetScalarRange(double minimum, double maximum);
    void SetScalarLookupTable(vtkLookupTable *table);
    void SetBoundsPadding(double paddingMm) { m_boundsPadding = std::max(0.0, paddingMm); }
    double *GetBounds() override;
    bool GetGpuEnabled() const { return m_gpuEnabled; }
    bool GetScalarColorEnabled() const { return m_scalarColorEnabled; }
    bool GetShaderFaulted() const { return m_shaderFaulted; }
    void ReleaseGraphicsResources(vtkWindow *window) override;
    void RenderPieceStart(vtkRenderer *ren, vtkActor *act) override;
    void RenderPieceFinish(vtkRenderer *ren, vtkActor *act) override;

protected:
    DeformationPolyDataMapper();
    ~DeformationPolyDataMapper() override;
    void ReplaceShaderPositionVC(std::map<vtkShader::Type, vtkShader *> shaders,
                                 vtkRenderer *ren, vtkActor *act) override;
    void ReplaceShaderNormal(std::map<vtkShader::Type, vtkShader *> shaders,
                             vtkRenderer *ren, vtkActor *act) override;
    void ReplaceShaderColor(std::map<vtkShader::Type, vtkShader *> shaders,
                            vtkRenderer *ren, vtkActor *act) override;
    void SetMapperShaderParameters(vtkOpenGLHelper &cellBO, vtkRenderer *ren,
                                   vtkActor *act) override;

private:
    core::CompiledDeformationModelPtr m_model;
    QVector<double> m_dofs;
    double m_scale = 1.0;
    bool m_gpuEnabled = false;
    bool m_shaderFaulted = false;
    bool m_tboDirty = true;
    int m_modeValue = 0;
    vtkSmartPointer<vtkOpenGLBufferObject> m_weightBuffer;
    vtkSmartPointer<vtkTextureObject> m_weightTexture;
    vtkSmartPointer<vtkTextureObject> m_lutTexture;
    std::array<unsigned char, 256 * 4> m_lutBytes{};
    bool m_lutDirty = true;
    bool m_scalarColorEnabled = false;
    int m_scalarField = 3;
    int m_scalarValueMode = 0;
    double m_scalarMinimum = 0.0;
    double m_scalarMaximum = 1.0;
    const void *m_attributeModel = nullptr;
    vtkOpenGLRenderWindow *m_contextWindow = nullptr;
    double m_boundsPadding = 0.0;
    double m_paddedBounds[6]{};
};
} // namespace fosd::visualization
