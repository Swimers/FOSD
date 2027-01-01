#ifndef HYYIFE_H
#define HYYIFE_H

#pragma once

#include "calculation/interfaces/IFrameIFE.h"

namespace fosd {
namespace Calculation {
class HYYIFE final : public IFrameIFE {
public:
    HYYIFE();

    bool supportsLinearWeightCompilation() const override { return true; }
    core::CompiledDeformationModelPtr compileModelWeights(
        const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const override;
    QString IFEId() const override;
    NodeDofs calculateDofs(const Strain &strain) const override;
    Displacement calculateDisplacement(const Point3D &point,
                                       const NodeDofs &nodeDofs) const override;

private:
    void initMatrix();
    Matrix m_matrix;
};

} // namespace Calculation
} // namespace fosd

#endif
