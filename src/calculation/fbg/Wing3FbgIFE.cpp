#include "Wing3FbgIFE.h"
#include "calculation/WeightCompiler.h"
#include <cmath>
#include <limits>

namespace fosd {
namespace Calculation {
namespace {

bool solve3x3(const std::array<std::array<double, 3>, 3> &a,
              std::array<std::array<double, 3>, 3> &inv) {
    const double c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    const double c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    const double c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    const double det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (!std::isfinite(det) || std::abs(det) <= 1e-12)
        return false;

    inv[0][0] = c00 / det;
    inv[1][0] = c01 / det;
    inv[2][0] = c02 / det;
    inv[0][1] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) / det;
    inv[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) / det;
    inv[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) / det;
    inv[0][2] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) / det;
    inv[1][2] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) / det;
    inv[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) / det;
    return true;
}

} // namespace

Wing3FbgIFE::Wing3FbgIFE() : Wing3FbgIFE(Settings{}) {}

Wing3FbgIFE::Wing3FbgIFE(const Settings &settings) : m_settings(settings) {
    initMatrix();
}

QString Wing3FbgIFE::IFEId() const {
    return QStringLiteral("FBG.Wing3");
}

void Wing3FbgIFE::initMatrix() {
    m_valid = false;
    m_matrix.clear();

    if (!std::isfinite(m_settings.wingLengthMm) || m_settings.wingLengthMm <= 0.0 ||
        !std::isfinite(m_settings.neutralPlaneZMm))
        return;

    for (int k = 0; k < SensorCount; ++k) {
        const double pos = m_settings.sensorPositionsMm[size_t(k)];
        const double zf = m_settings.neutralDistanceMm[size_t(k)];
        if (!std::isfinite(pos) || pos < 0.0 || pos > m_settings.wingLengthMm ||
            !std::isfinite(zf) || std::abs(zf) <= 1e-9)
            return;
    }

    const double lengthM = m_settings.wingLengthMm / 1000.0;
    const double elementLength = lengthM * 0.5;

    // Curvature psi(x) = d(thetaY)/dx = -d^2w/dx^2 = strain(x) / z_f(x),
    // piecewise linear on [0, Le] and [Le, 2*Le] with nodal values [psi0, psi1, psi2].
    std::array<std::array<double, 3>, SensorCount> h{};
    for (int k = 0; k < SensorCount; ++k) {
        const double xM = m_settings.sensorPositionsMm[size_t(k)] / 1000.0;
        if (xM <= elementLength) {
            const double r = xM / elementLength;
            h[size_t(k)] = {{1.0 - r, r, 0.0}};
        } else {
            const double r = (xM - elementLength) / elementLength;
            h[size_t(k)] = {{0.0, 1.0 - r, r}};
        }
    }

    // Solve strain -> nodal curvatures [psi0, psi1, psi2].
    std::array<std::array<double, SensorCount>, 3> psiFromStrain{};
    if (m_settings.enforceZeroTipMoment) {
        // Free tip at x = L has zero bending moment => psi2 = 0.
        // Solve 3x2 normal equations (H2^T * H2) * [psi0, psi1]^T = H2^T * (strain / zf).
        double a00 = 0.0, a01 = 0.0, a11 = 0.0;
        for (int k = 0; k < SensorCount; ++k) {
            a00 += h[size_t(k)][0] * h[size_t(k)][0];
            a01 += h[size_t(k)][0] * h[size_t(k)][1];
            a11 += h[size_t(k)][1] * h[size_t(k)][1];
        }
        const double det = a00 * a11 - a01 * a01;
        if (!std::isfinite(det) || std::abs(det) <= 1e-12)
            return;
        for (int k = 0; k < SensorCount; ++k) {
            const double invZf = 1000.0 / m_settings.neutralDistanceMm[size_t(k)];
            const double h0 = h[size_t(k)][0];
            const double h1 = h[size_t(k)][1];
            psiFromStrain[0][size_t(k)] = ((a11 * h0 - a01 * h1) / det) * invZf;
            psiFromStrain[1][size_t(k)] = ((-a01 * h0 + a00 * h1) / det) * invZf;
            psiFromStrain[2][size_t(k)] = 0.0;
        }
    } else {
        std::array<std::array<double, 3>, 3> hInv{};
        if (!solve3x3(h, hInv))
            return;
        for (int node = 0; node < 3; ++node) {
            for (int k = 0; k < SensorCount; ++k) {
                const double invZf = 1000.0 / m_settings.neutralDistanceMm[size_t(k)];
                psiFromStrain[size_t(node)][size_t(k)] = hInv[size_t(node)][size_t(k)] * invZf;
            }
        }
    }

    // Exact integration from clamped root x = 0 (w0 = 0, thetaY0 = 0) into the
    // 22-DOF 2-element beam layout used by HYYIFE::calculateDisplacement:
    //   d[6]  = thetaY(L/4)  = (Le/8)  * (3*psi0 + psi1)
    //   d[10] = w(L/2)       = -(Le^2/6) * (2*psi0 + psi1)
    //   d[12] = thetaY(L/2)  = (Le/2)  * (psi0 + psi1)
    //   d[14] = thetaY(3L/4) = (Le/8)  * (4*psi0 + 7*psi1 + psi2)
    //   d[18] = w(L)         = -(Le^2/6) * (5*psi0 + 6*psi1 + psi2)
    //   d[20] = thetaY(L)    = (Le/2)  * (psi0 + 2*psi1 + psi2)
    m_matrix.assign(DofCount, std::vector<double>(SensorCount, 0.0));
    const double le = elementLength;
    const double le2 = elementLength * elementLength;
    for (int k = 0; k < SensorCount; ++k) {
        const double p0 = psiFromStrain[0][size_t(k)];
        const double p1 = psiFromStrain[1][size_t(k)];
        const double p2 = psiFromStrain[2][size_t(k)];
        m_matrix[6][size_t(k)] = (le / 8.0) * (3.0 * p0 + p1);
        m_matrix[10][size_t(k)] = -(le2 / 6.0) * (2.0 * p0 + p1);
        m_matrix[12][size_t(k)] = (le / 2.0) * (p0 + p1);
        m_matrix[14][size_t(k)] = (le / 8.0) * (4.0 * p0 + 7.0 * p1 + p2);
        m_matrix[18][size_t(k)] = -(le2 / 6.0) * (5.0 * p0 + 6.0 * p1 + p2);
        m_matrix[20][size_t(k)] = (le / 2.0) * (p0 + 2.0 * p1 + p2);
    }
    m_valid = true;
}

NodeDofs Wing3FbgIFE::calculateDofs(const Strain &strain) const {
    if (!m_valid || strain.size() != SensorCount)
        return {};
    for (double value : strain)
        if (!std::isfinite(value))
            return {};

    NodeDofs dofs(DofCount, 0.0);
    for (size_t row = 0; row < m_matrix.size(); ++row)
        for (size_t col = 0; col < SensorCount; ++col)
            dofs[row] += m_matrix[row][col] * strain[col];
    return dofs;
}

core::CompiledDeformationModelPtr Wing3FbgIFE::compileModelWeights(
    const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const {
    if (!m_valid)
        return nullptr;
    return detail::compileBeamWeights(model, IFEId(), modelRevision, configurationRevision,
                                      DofCount, m_settings.wingLengthMm, m_settings.neutralPlaneZMm);
}

Displacement Wing3FbgIFE::calculateDisplacement(const Point3D &point,
                                                const NodeDofs &nodeDofs) const {
    if (!m_valid || nodeDofs.size() != DofCount)
        return {{std::numeric_limits<double>::quiet_NaN(),
                 std::numeric_limits<double>::quiet_NaN(),
                 std::numeric_limits<double>::quiet_NaN()}};
    if (point.x < 0.0 || point.x > m_settings.wingLengthMm)
        return {{0.0, 0.0, 0.0}};

    const double xPara = point.x / 1000.0;
    const double yPara = point.y / 1000.0;
    const double zPara = (point.z - m_settings.neutralPlaneZMm) / 1000.0;
    const double elementLength = (m_settings.wingLengthMm / 1000.0) * 0.5;
    const bool firstElement = xPara <= elementLength;
    const int left = firstElement ? 0 : 8;
    const int middle = firstElement ? 6 : 14;
    const int right = firstElement ? 8 : 16;
    const double leftX = firstElement ? 0.0 : elementLength;
    const double x = 2.0 * (xPara - leftX) / elementLength - 1.0;
    const double xSquared = x * x;
    const double leftWeight = 0.5 * (1.0 - x);
    const double rightWeight = 0.5 * (1.0 + x);
    const double quadraticLeft = 0.5 * x * (x - 1.0);
    const double quadraticMiddle = 1.0 - xSquared;
    const double quadraticRight = 0.5 * x * (x + 1.0);
    const double cubicFactor = elementLength / 24.0 * (1.0 - xSquared);
    const double cubicLeft = cubicFactor * (2.0 * x - 3.0);
    const double cubicMiddle = cubicFactor * (-4.0 * x);
    const double cubicRight = cubicFactor * (2.0 * x + 3.0);

    const double u = leftWeight * nodeDofs[size_t(left)] + rightWeight * nodeDofs[size_t(right)];
    const double v = leftWeight * nodeDofs[size_t(left + 1)] -
                     cubicLeft * nodeDofs[size_t(left + 5)] -
                     cubicMiddle * nodeDofs[size_t(middle + 1)] +
                     rightWeight * nodeDofs[size_t(right + 1)] -
                     cubicRight * nodeDofs[size_t(right + 5)];
    const double w = leftWeight * nodeDofs[size_t(left + 2)] +
                     cubicLeft * nodeDofs[size_t(left + 4)] +
                     cubicMiddle * nodeDofs[size_t(middle)] +
                     rightWeight * nodeDofs[size_t(right + 2)] +
                     cubicRight * nodeDofs[size_t(right + 4)];
    const double thetaX =
        leftWeight * nodeDofs[size_t(left + 3)] + rightWeight * nodeDofs[size_t(right + 3)];
    const double thetaY = quadraticLeft * nodeDofs[size_t(left + 4)] +
                          quadraticMiddle * nodeDofs[size_t(middle)] +
                          quadraticRight * nodeDofs[size_t(right + 4)];
    const double thetaZ = quadraticLeft * nodeDofs[size_t(left + 5)] +
                          quadraticMiddle * nodeDofs[size_t(middle + 1)] +
                          quadraticRight * nodeDofs[size_t(right + 5)];
    return {{u + zPara * thetaY - yPara * thetaZ, v - zPara * thetaX, w + yPara * thetaX}};
}

} // namespace Calculation
} // namespace fosd
