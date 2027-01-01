#pragma once

#include "calculation/interfaces/IFrameIFE.h"
#include "config/interfaces/CoreParameters.h"
#include <memory>

namespace fosd {
namespace Calculation {

class ImuBSplineIFE final : public IFrameIFE {
public:
    struct Settings {
        double firstSensorXMm = 150.0;
        double firstSensorYMm = 210.0;
        double spacingXMm = 200.0;
        double spacingYMm = 200.0;
        double minimumAbsNz = 0.10;
        double lambda = 0.0;
        ImuMountingOrder mountingOrder;
        // Weights are indexed by mounting position.
        std::array<double, core::ImuCount> weights{{1, 1, 1, 1, 1, 1, 1, 1}};
        bool containsXY(double xMm, double yMm) const;
    };

    ImuBSplineIFE();
    explicit ImuBSplineIFE(const Settings &settings);
    ~ImuBSplineIFE() override;

    // Reference and target use the same layout and body-to-world convention.
    // Relative normals are computed via R_rel = R_ref^T * R_cur, n = R_rel * [0;0;1].
    // A rejected reference leaves the previous reference usable.
    bool setReferenceFrame(const core::ImuFrame &frame);
    NodeDofs calculateFrameDofs(const core::ImuFrame &frame) const;

    bool supportsLinearWeightCompilation() const override { return true; }
    core::CompiledDeformationModelPtr compileModelWeights(
        const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const override;
    QString IFEId() const override;
    // Packed [w,x,y,z] quaternions in ascending bus address order. Empty on failure.
    NodeDofs calculateDofs(const Strain &measurements) const override;
    // Returns (0,0,z_relative) in metres. Invalid queries return nonfinite z.
    Displacement calculateDisplacement(const Point3D &point,
                                       const NodeDofs &nodeDofs) const override;

private:
    struct SurfaceSolver;
    struct ReferenceState;
    std::unique_ptr<const SurfaceSolver> m_solver;
    std::unique_ptr<ReferenceState> m_reference;
};

} // namespace Calculation
} // namespace fosd
