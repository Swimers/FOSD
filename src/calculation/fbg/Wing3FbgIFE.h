#pragma once

#include "calculation/interfaces/IFrameIFE.h"
#include <array>

namespace fosd {
namespace Calculation {

// 3-channel cantilever wing inverse beam element (iBeam3, 2 equal elements).
// Reuses HYYIFE's 2-element quadratic-rotation / cubic-deflection beam shape
// function with clamped root at x = 0 and 3 spanwise FBG strain sensors.
class Wing3FbgIFE final : public IFrameIFE {
public:
    static constexpr int SensorCount = 3;
    static constexpr int DofCount = 22;

    struct Settings {
        // Wing span along X in millimetres: [0, wingLengthMm], fixed root at x = 0.
        double wingLengthMm = 1600.0;
        // 3 equally spaced FBG stations: middle 3 segments of 5 equal span divisions
        // (0.3L, 0.5L, 0.7L = 480, 800, 1120 mm for L = 1600 mm).
        std::array<double, SensorCount> sensorPositionsMm{{480.0, 800.0, 1120.0}};
        // Signed distance from neutral plane to FBG fiber in millimetres.
        // Negative = lower surface (-32 mm below neutral plane).
        std::array<double, SensorCount> neutralDistanceMm{{-32.0, -32.0, -32.0}};
        // Neutral plane Z coordinate in millimetres.
        double neutralPlaneZMm = 0.0;
        // Enforce cantilever free-tip zero bending moment (curvature = 0 at x = L).
        bool enforceZeroTipMoment = true;
    };

    Wing3FbgIFE();
    explicit Wing3FbgIFE(const Settings &settings);

    bool isValid() const {
        return m_valid;
    }
    const Settings &settings() const {
        return m_settings;
    }

    bool supportsLinearWeightCompilation() const override { return true; }
    core::CompiledDeformationModelPtr compileModelWeights(
        const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const override;
    QString IFEId() const override;
    // Strictly requires 3 finite calibrated strain values. Returns empty on failure.
    NodeDofs calculateDofs(const Strain &strain) const override;
    // Model coordinates are in millimetres; returned displacements are in metres.
    Displacement calculateDisplacement(const Point3D &point,
                                       const NodeDofs &nodeDofs) const override;

private:
    void initMatrix();

    Settings m_settings;
    Matrix m_matrix;
    bool m_valid = false;
};

} // namespace Calculation
} // namespace fosd
