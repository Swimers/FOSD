#pragma once

#include "calculation/interfaces/IFrameIFE.h"
#include "config/interfaces/CoreParameters.h"
#include <memory>

namespace fosd {
namespace Calculation {

// Ports the nonlinear 3D surface reconstruction algorithms from
// doc/references/IMU/three_methods_1m_yaw.m (2022 Lagrange 6x3 and Q8 3x1 patch)
// using the same IFrameIFE displacement output contract as ImuBSplineIFE.
class ImuMembraneIFE final : public IFrameIFE {
public:
    enum class SurfaceType { Lagrange, Q8 };

    struct Settings {
        SurfaceType surfaceType = SurfaceType::Lagrange;
        double minXMm = 0.0;
        double maxXMm = 1000.0;
        double minYMm = 0.0;
        double maxYMm = 1000.0;
        double minimumNz = 0.10;
        double yawToleranceDeg = 1.0;
        double wNormal = 20.0;
        double wMetric = 0.0;   // <= 0 uses 2 * sqrt(54 / 8)
        double wQ8Smooth = 0.0; // <= 0 uses 2 * sqrt(6 / 8)
        double wTinyReg = 1e-3;
        int maxIterations = 80;
        // Addresses ordered top row (Y=750, X=125..875) then bottom row (Y=250, X=125..875).
        std::array<int, core::ImuCount> sensorAddresses{{0x50, 0x51, 0x52, 0x53,
                                                         0x54, 0x55, 0x56, 0x57}};
        bool containsXY(double xMm, double yMm) const;
    };

    explicit ImuMembraneIFE(SurfaceType type = SurfaceType::Lagrange);
    explicit ImuMembraneIFE(const Settings &settings);
    ~ImuMembraneIFE() override;

    // Flat reference frame matching the same installation and heading baseline.
    // Calibrated frames use R = R_cur * R0^T (normal_yaw mode).
    bool setReferenceFrame(const core::ImuFrame &frame);
    NodeDofs calculateFrameDofs(const core::ImuFrame &frame) const;

    bool supportsLinearWeightCompilation() const override { return true; }
    core::CompiledDeformationModelPtr compileModelWeights(
        const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const override;
    QString IFEId() const override;
    // Packed [w,x,y,z] quaternions in ascending bus address order (0x50..0x57).
    // Returns 18 * 3 = 54 node coordinates (cm) on success, empty on failure.
    NodeDofs calculateDofs(const Strain &measurements) const override;
    // Returns (dx, dy, dz) in metres. Out-of-domain or invalid queries return NaNs.
    Displacement calculateDisplacement(const Point3D &point,
                                       const NodeDofs &nodeDofs) const override;

    SurfaceType surfaceType() const;

private:
    struct Solver;
    struct ReferenceState;
    std::unique_ptr<const Solver> m_solver;
    std::unique_ptr<ReferenceState> m_reference;
};

} // namespace Calculation
} // namespace fosd
