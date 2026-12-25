#pragma once
#include "calculation/IFrameIFE.h"
#include "core/Datamodel/FrameData.h"
#include "core/Datamodel/ModelData.h"
#include <QJsonObject>

namespace fosd {
namespace Calculation {

// Timoshenko inverse elements. Inputs are dimensionless directional strains.
// Internal order: six global [mm,rad] nodes then five local [ry,rz] midpoints.
class YzxFiveIFE final : public IFrameIFE {
public:
    enum { SensorCount = 30, DofCount = 46 };
    explicit YzxFiveIFE(const QJsonObject &geometry);
    bool isValid() const {
        return !m_transfer.empty();
    }
    QString IFEId() const override {
        return QStringLiteral("YZX.Five.IFE");
    }
    NodeDofs calculateDofs(const Strain &measurements) const override;
    Displacement calculateDisplacement(const Point3D &point, const NodeDofs &dofs) const override;
    std::array<double, 6> sampleLocal(int beam, double xMm, const NodeDofs &dofs) const;
    static bool matchesMesh(const core::ModelData &model, const QJsonObject &geometry);
    static Strain wavelengths(const core::WavelengthFrame &frame, QVector<int> *indices = nullptr);
    static Strain directional(const Strain &values, const Strain &reference);

private:
    Matrix m_transfer;
};

} // namespace Calculation
} // namespace fosd
