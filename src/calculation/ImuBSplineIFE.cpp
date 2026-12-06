#include "ImuBSplineIFE.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace fosd {
namespace Calculation {
namespace {

constexpr int SamplesX = 4;
constexpr int SamplesY = 2;
constexpr int PatchesX = SamplesX / 2;
constexpr int PatchesY = SamplesY / 2;
constexpr int ControlsX = PatchesX + 2;
constexpr int ControlCount = ControlsX * (PatchesY + 2);
constexpr int SystemSize = ControlCount + 1;
constexpr int QuaternionSize = 4;
static_assert(SamplesX * SamplesY == core::ImuCount, "The spline needs a 4x2 IMU grid");

double sampleCoordinate(double positionMm, double firstSensorMm, double spacingMm) {
    return (positionMm - firstSensorMm) / spacingMm + 0.5;
}

bool insideDomain(double u, double v) {
    return u >= 0.0 && u <= SamplesX && v >= 0.0 && v <= SamplesY;
}

using Vector3 = std::array<double, 3>;
using Row = std::array<double, ControlCount>;
using SystemVector = std::array<double, SystemSize>;
using SystemMatrix = std::array<SystemVector, SystemSize>;

struct Basis {
    Vector3 value;
    Vector3 first;
};

Basis quadraticBasis(double t) {
    return {{0.5 - t / 2.0 + t * t / 8.0, 0.5 + t / 2.0 - t * t / 4.0, t * t / 8.0},
            {-0.5 + t / 4.0, 0.5 - t / 2.0, t / 4.0}};
}

int controlIndex(int patchX, int patchY, int i, int j) {
    return patchX + i + ControlsX * (patchY + j);
}

Row tensorRow(int patchX, int patchY, const Vector3 &basisX, const Vector3 &basisY) {
    Row row{};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            row[controlIndex(patchX, patchY, i, j)] = basisX[i] * basisY[j];
    return row;
}

void addOuterProduct(SystemMatrix &matrix, const Row &row, double weight) {
    for (int i = 0; i < ControlCount; ++i)
        for (int j = 0; j < ControlCount; ++j)
            matrix[i][j] += weight * row[i] * row[j];
}

void addFairing(SystemMatrix &matrix, double lambda) {
    if (lambda == 0.0)
        return;
    const double g = std::sqrt(3.0 / 5.0);
    const std::array<double, 3> nodes{{1.0 - g, 1.0, 1.0 + g}};
    const std::array<double, 3> weights{{5.0 / 9.0, 8.0 / 9.0, 5.0 / 9.0}};
    const Vector3 second{{0.25, -0.5, 0.25}};
    // Paper Eq. (19): integrate h_uu^2 + 2*h_uv^2 + h_vv^2 on each patch.
    for (int patchY = 0; patchY < PatchesY; ++patchY) {
        for (int patchX = 0; patchX < PatchesX; ++patchX) {
            for (int j = 0; j < 3; ++j) {
                const auto v = quadraticBasis(nodes[j]);
                for (int i = 0; i < 3; ++i) {
                    const auto u = quadraticBasis(nodes[i]);
                    const double weight = lambda * weights[i] * weights[j];
                    addOuterProduct(matrix, tensorRow(patchX, patchY, second, v.value), weight);
                    addOuterProduct(matrix, tensorRow(patchX, patchY, u.first, v.first), 2.0 * weight);
                    addOuterProduct(matrix, tensorRow(patchX, patchY, u.value, second), weight);
                }
            }
        }
    }
}

// The paper's anchored KKT system is only 13x13. Pivoted LU handles the
// indefinite matrix and lets regular frames reuse one factorization.
class Factorization {
public:
    void factor(SystemMatrix matrix) {
        m_valid = false;
        double scale = 0.0;
        for (const auto &row : matrix) {
            for (double value : row) {
                if (!std::isfinite(value))
                    return;
                scale = std::max(scale, std::abs(value));
            }
        }
        const double tolerance = SystemSize * std::numeric_limits<double>::epsilon() * scale;
        for (int col = 0; col < SystemSize; ++col) {
            int pivot = col;
            for (int row = col + 1; row < SystemSize; ++row)
                if (std::abs(matrix[row][col]) > std::abs(matrix[pivot][col]))
                    pivot = row;
            if (std::abs(matrix[pivot][col]) <= tolerance)
                return;
            m_pivots[col] = pivot;
            std::swap(matrix[col], matrix[pivot]);
            for (int row = col + 1; row < SystemSize; ++row) {
                matrix[row][col] /= matrix[col][col];
                for (int j = col + 1; j < SystemSize; ++j)
                    matrix[row][j] -= matrix[row][col] * matrix[col][j];
            }
        }
        m_lu = matrix;
        m_valid = true;
    }

    NodeDofs solve(SystemVector rhs) const {
        if (!m_valid)
            return {};
        for (int i = 0; i < SystemSize; ++i)
            std::swap(rhs[i], rhs[m_pivots[i]]);
        for (int i = 0; i < SystemSize; ++i)
            for (int j = 0; j < i; ++j)
                rhs[i] -= m_lu[i][j] * rhs[j];
        for (int i = SystemSize - 1; i >= 0; --i) {
            for (int j = i + 1; j < SystemSize; ++j)
                rhs[i] -= m_lu[i][j] * rhs[j];
            rhs[i] /= m_lu[i][i];
        }
        if (!std::all_of(rhs.begin(), rhs.end(), [](double n) { return std::isfinite(n); }))
            return {};
        return NodeDofs(rhs.begin(), rhs.begin() + ControlCount);
    }

private:
    SystemMatrix m_lu{};
    std::array<int, SystemSize> m_pivots{};
    bool m_valid = false;
};

Strain flattenFrame(const core::ImuFrame &frame) {
    Strain measurements(core::ImuCount * QuaternionSize);
    std::array<bool, core::ImuCount> seen{};
    for (const auto &sample : frame.samples) {
        const int index = sample.address - core::ImuFirstAddress;
        if (index < 0 || index >= core::ImuCount || seen[index])
            return {};
        seen[index] = true;
        std::copy(sample.quaternionWxyz.begin(), sample.quaternionWxyz.end(),
                  measurements.begin() + index * QuaternionSize);
    }
    return measurements;
}

bool normalFromQuaternion(const double *q, Vector3 &normal) {
    double magnitudeSquared = 0.0;
    for (int i = 0; i < QuaternionSize; ++i)
        magnitudeSquared += q[i] * q[i];
    const double magnitude = std::sqrt(magnitudeSquared);
    if (!std::isfinite(magnitude) || magnitude <= 1e-8)
        return false;
    const double w = q[0] / magnitude, x = q[1] / magnitude;
    const double y = q[2] / magnitude, z = q[3] / magnitude;
    normal = {{2.0 * (x * z + y * w), 2.0 * (y * z - x * w), 1.0 - 2.0 * (x * x + y * y)}};
    if (normal[2] < 0.0)
        for (double &component : normal)
            component = -component;
    return true;
}

} // namespace

struct ImuBSplineIFE::SurfaceSolver {
    explicit SurfaceSolver(const Settings &settings) : settings(settings) {
        if (!std::isfinite(settings.firstSensorXMm) || !std::isfinite(settings.firstSensorYMm) ||
            !std::isfinite(settings.spacingXMm) || settings.spacingXMm <= 0.0 ||
            !std::isfinite(settings.spacingYMm) || settings.spacingYMm <= 0.0 ||
            !std::isfinite(settings.lambda) || settings.lambda < 0.0 ||
            !(settings.minimumAbsNz > 0.0 && settings.minimumAbsNz <= 1.0) ||
            !settings.mountingOrder.isValid())
            return;
        int enabled = 0;
        for (double weight : settings.weights) {
            if (!std::isfinite(weight) || weight < 0.0)
                return;
            enabled += weight > 0.0;
        }
        if (enabled < 4)
            return;

        // Paper Sec. 3.2: h(0,0) is the mean of the four corner controls.
        for (int j = 0; j < 2; ++j) {
            for (int i = 0; i < 2; ++i) {
                const int index = controlIndex(0, 0, i, j);
                baseMatrix[index][ControlCount] = baseMatrix[ControlCount][index] = 1.0;
            }
        }
        addFairing(baseMatrix, settings.lambda);
        auto regularMatrix = baseMatrix;
        for (int index = 0; index < core::ImuCount; ++index) {
            quaternionOffset[index] = QuaternionSize *
                (settings.mountingOrder.sensorAddresses[index] - core::ImuFirstAddress);
            const int i = index % SamplesX, j = index / SamplesX;
            const auto u = quadraticBasis(0.5 + i % 2);
            const auto v = quadraticBasis(0.5 + j % 2);
            slopeU[index] = tensorRow(i / 2, j / 2, u.first, v.value);
            slopeV[index] = tensorRow(i / 2, j / 2, u.value, v.first);
            addOuterProduct(regularMatrix, slopeU[index], settings.weights[index]);
            addOuterProduct(regularMatrix, slopeV[index], settings.weights[index]);
        }
        regular.factor(regularMatrix);
        valid = true;
    }

    NodeDofs fit(const Strain &measurements) const {
        if (!valid || measurements.size() != core::ImuCount * QuaternionSize)
            return {};

        SystemVector rhs{};
        std::array<Vector3, core::ImuCount> normals{};
        bool allRegular = true;
        for (int index = 0; index < core::ImuCount; ++index) {
            const double weight = settings.weights[index];
            if (weight == 0.0)
                continue;
            auto &n = normals[index];
            if (!normalFromQuaternion(measurements.data() + quaternionOffset[index], n))
                return {};
            if (n[2] < settings.minimumAbsNz) {
                allRegular = false;
                continue;
            }
            const double bu = -weight * (settings.spacingXMm / 1000.0) * n[0] / n[2];
            const double bv = -weight * (settings.spacingYMm / 1000.0) * n[1] / n[2];
            for (int i = 0; i < ControlCount; ++i)
                rhs[i] += slopeU[index][i] * bu + slopeV[index][i] * bv;
        }
        if (allRegular)
            return regular.solve(rhs);

        auto matrix = baseMatrix;
        for (int index = 0; index < core::ImuCount; ++index) {
            const double weight = settings.weights[index];
            if (weight == 0.0)
                continue;
            const auto &n = normals[index];
            if (n[2] >= settings.minimumAbsNz) {
                addOuterProduct(matrix, slopeU[index], weight);
                addOuterProduct(matrix, slopeV[index], weight);
            } else {
                // Paper Eq. (17): keep the slope relation without dividing by nz.
                Row row{};
                for (int i = 0; i < ControlCount; ++i)
                    row[i] = n[1] * slopeU[index][i] - n[0] * slopeV[index][i];
                addOuterProduct(matrix, row, weight);
            }
        }
        Factorization fallback;
        fallback.factor(matrix);
        return fallback.solve(rhs);
    }

    const Settings settings;
    bool valid = false;
    SystemMatrix baseMatrix{};
    std::array<int, core::ImuCount> quaternionOffset{};
    std::array<Row, core::ImuCount> slopeU{}, slopeV{};
    Factorization regular;
};

ImuBSplineIFE::ImuBSplineIFE() : ImuBSplineIFE(Settings{}) {}

ImuBSplineIFE::ImuBSplineIFE(const Settings &settings) : m_solver(new SurfaceSolver(settings)) {}

ImuBSplineIFE::~ImuBSplineIFE() = default;

bool ImuBSplineIFE::Settings::containsXY(double xMm, double yMm) const {
    return insideDomain(sampleCoordinate(xMm, firstSensorXMm, spacingXMm),
                        sampleCoordinate(yMm, firstSensorYMm, spacingYMm));
}

QString ImuBSplineIFE::IFEId() const { return QStringLiteral("IMU.BSpline"); }

bool ImuBSplineIFE::setReferenceFrame(const core::ImuFrame &frame) {
    auto reference = m_solver->fit(flattenFrame(frame));
    if (reference.empty())
        return false;
    m_reference.swap(reference);
    return true;
}

NodeDofs ImuBSplineIFE::calculateFrameDofs(const core::ImuFrame &frame) const {
    return calculateDofs(flattenFrame(frame));
}

NodeDofs ImuBSplineIFE::calculateDofs(const Strain &measurements) const {
    if (m_reference.empty())
        return {};
    auto current = m_solver->fit(measurements);
    // The shared spline basis is linear in the controls, so evaluate only the difference.
    for (size_t i = 0; i < current.size(); ++i)
        current[i] -= m_reference[i];
    return current;
}

Displacement ImuBSplineIFE::calculateDisplacement(const Point3D &point, const NodeDofs &dofs) const {
    const auto &settings = m_solver->settings;
    const double u = sampleCoordinate(point.x, settings.firstSensorXMm, settings.spacingXMm);
    const double v = sampleCoordinate(point.y, settings.firstSensorYMm, settings.spacingYMm);
    if (dofs.size() != ControlCount || !insideDomain(u, v))
        return {{0.0, 0.0, std::numeric_limits<double>::quiet_NaN()}};

    const int patchX = std::min(int(u / 2.0), PatchesX - 1);
    const int patchY = std::min(int(v / 2.0), PatchesY - 1);
    const auto basisX = quadraticBasis(u - 2.0 * patchX);
    const auto basisY = quadraticBasis(v - 2.0 * patchY);
    double dz = 0.0;
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            dz += dofs[controlIndex(patchX, patchY, i, j)] * basisX.value[i] * basisY.value[j];
    return {{0.0, 0.0, dz}};
}

} // namespace Calculation
} // namespace fosd
