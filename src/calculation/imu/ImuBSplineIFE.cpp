#include "ImuBSplineIFE.h"
#include "calculation/WeightCompiler.h"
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
constexpr int ControlsY = PatchesY + 2;
constexpr int ControlCount = ControlsX * ControlsY;
constexpr int SystemSize = ControlCount + 1;
constexpr int QuaternionSize = 4;
static_assert(SamplesX * SamplesY == core::ImuCount, "The spline needs a 4x2 IMU grid");
static_assert(ControlCount == 12, "Paper uniform bi-quadratic B-spline for 4x2 grid uses 12 controls");

double sampleCoordinate(double positionMm, double firstSensorMm, double spacingMm) {
    return (positionMm - firstSensorMm) / spacingMm + 0.5;
}

bool insideDomain(double u, double v) {
    return u >= 0.0 && u <= SamplesX && v >= 0.0 && v <= SamplesY;
}

using Vector3 = std::array<double, 3>;
using Matrix3 = std::array<Vector3, 3>;
using Row = std::array<double, ControlCount>;
using SystemVector = std::array<double, SystemSize>;
using SystemMatrix = std::array<SystemVector, SystemSize>;

struct QuadBasis {
    Vector3 value{};
    Vector3 first{};
    Vector3 second{};
};

// Yamaura et al. (CAD 63, 2015), Sec. 3.1--3.4 uniform quadratic basis on t in [0, 2].
QuadBasis quadBasis2(double t) {
    QuadBasis out;
    out.value = {{0.5 - 0.5 * t + 0.125 * t * t, 0.5 + 0.5 * t - 0.25 * t * t, 0.125 * t * t}};
    out.first = {{-0.5 + 0.25 * t, 0.5 - 0.5 * t, 0.25 * t}};
    out.second = {{0.25, -0.5, 0.25}};
    return out;
}

Row patchTensorRow(int pu, int pv, const Vector3 &bu, const Vector3 &bv) {
    Row row{};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            row[(pu + i) + ControlsX * (pv + j)] = bu[i] * bv[j];
    return row;
}

void addOuterProduct(SystemMatrix &matrix, const Row &row, double weight) {
    for (int i = 0; i < ControlCount; ++i)
        for (int j = 0; j < ControlCount; ++j)
            matrix[i][j] += weight * row[i] * row[j];
}

// Paper Eq. (19)--(20): exact 3-point Gauss-Legendre integration of h_uu^2 + 2*h_uv^2 + h_vv^2.
void addFairing(SystemMatrix &matrix, double lambda) {
    if (lambda <= 0.0)
        return;
    const double g = std::sqrt(3.0 / 5.0);
    const std::array<double, 3> nodes{{-g, 0.0, g}};
    const std::array<double, 3> weights{{5.0 / 9.0, 8.0 / 9.0, 5.0 / 9.0}};
    for (int pv = 0; pv < PatchesY; ++pv) {
        for (int pu = 0; pu < PatchesX; ++pu) {
            for (int iv = 0; iv < 3; ++iv) {
                const auto bv = quadBasis2(1.0 + nodes[iv]);
                for (int iu = 0; iu < 3; ++iu) {
                    const auto bu = quadBasis2(1.0 + nodes[iu]);
                    const double w = lambda * weights[iu] * weights[iv];
                    addOuterProduct(matrix, patchTensorRow(pu, pv, bu.second, bv.value), w);
                    addOuterProduct(matrix, patchTensorRow(pu, pv, bu.first, bv.first), 2.0 * w);
                    addOuterProduct(matrix, patchTensorRow(pu, pv, bu.value, bv.second), w);
                }
            }
        }
    }
}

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

bool rotationFromQuaternionWxyz(const double *q, Matrix3 &rotm) {
    double magnitudeSquared = 0.0;
    for (int i = 0; i < QuaternionSize; ++i) {
        if (!std::isfinite(q[i]))
            return false;
        magnitudeSquared += q[i] * q[i];
    }
    const double magnitude = std::sqrt(magnitudeSquared);
    if (!std::isfinite(magnitude) || magnitude <= 1e-8)
        return false;
    const double w = q[0] / magnitude, x = q[1] / magnitude;
    const double y = q[2] / magnitude, z = q[3] / magnitude;
    rotm = {{{{1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w)}},
             {{2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w)}},
             {{2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y)}}}};
    return true;
}

// Matches MATLAB relativeNormal(qReference, qCurrent, "bodyToWorld"):
// Rrelative = R0.' * R1, n = Rrelative * [0; 0; 1], normalized with n(3) >= 0.
bool relativeNormalFromRotations(const Matrix3 &r0, const Matrix3 &r1, Vector3 &normal) {
    const Vector3 z1{{r1[0][2], r1[1][2], r1[2][2]}};
    normal = {{r0[0][0] * z1[0] + r0[1][0] * z1[1] + r0[2][0] * z1[2],
               r0[0][1] * z1[0] + r0[1][1] * z1[1] + r0[2][1] * z1[2],
               r0[0][2] * z1[0] + r0[1][2] * z1[1] + r0[2][2] * z1[2]}};
    const double norm = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    if (!std::isfinite(norm) || norm <= 1e-12)
        return false;
    for (double &component : normal)
        component /= norm;
    if (normal[2] < 0.0)
        for (double &component : normal)
            component = -component;
    return true;
}

} // namespace

struct ImuBSplineIFE::ReferenceState {
    std::array<Matrix3, core::ImuCount> rotations{};
};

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

        // Paper Sec. 3.2: KKT anchor h(0,0) = (h00 + h10 + h01 + h11) / 4 = z0 = 0.
        for (int index : {0, 1, ControlsX, ControlsX + 1})
            baseMatrix[index][ControlCount] = baseMatrix[ControlCount][index] = 1.0;

        addFairing(baseMatrix, settings.lambda);
        auto regularMatrix = baseMatrix;
        for (int index = 0; index < core::ImuCount; ++index) {
            quaternionOffset[index] =
                QuaternionSize * (settings.mountingOrder.sensorAddresses[index] - core::ImuFirstAddress);
            const int ix = index % SamplesX;
            const int iy = index / SamplesX;
            const int pu = ix / 2;
            const int pv = iy / 2;
            const double u = 0.5 + double(ix % 2);
            const double v = 0.5 + double(iy % 2);
            const auto bu = quadBasis2(u);
            const auto bv = quadBasis2(v);
            slopeU[index] = patchTensorRow(pu, pv, bu.first, bv.value);
            slopeV[index] = patchTensorRow(pu, pv, bu.value, bv.first);
            if (settings.weights[index] > 0.0) {
                addOuterProduct(regularMatrix, slopeU[index], settings.weights[index]);
                addOuterProduct(regularMatrix, slopeV[index], settings.weights[index]);
            }
        }
        regular.factor(regularMatrix);
        valid = true;
    }

    bool extractReference(const Strain &measurements, ReferenceState &out) const {
        if (!valid || measurements.size() != core::ImuCount * QuaternionSize)
            return false;
        for (int index = 0; index < core::ImuCount; ++index) {
            if (settings.weights[index] == 0.0) {
                out.rotations[index] = {{{{1.0, 0.0, 0.0}}, {{0.0, 1.0, 0.0}}, {{0.0, 0.0, 1.0}}}};
                continue;
            }
            if (!rotationFromQuaternionWxyz(measurements.data() + quaternionOffset[index],
                                            out.rotations[index]))
                return false;
        }
        return true;
    }

    NodeDofs fitRelative(const ReferenceState &reference, const Strain &measurements) const {
        if (!valid || measurements.size() != core::ImuCount * QuaternionSize)
            return {};

        SystemVector rhs{};
        std::array<Vector3, core::ImuCount> normals{};
        bool allRegular = true;
        int regularCount = 0;
        for (int index = 0; index < core::ImuCount; ++index) {
            const double weight = settings.weights[index];
            if (weight == 0.0)
                continue;
            Matrix3 rCurrent{};
            if (!rotationFromQuaternionWxyz(measurements.data() + quaternionOffset[index], rCurrent))
                return {};
            auto &n = normals[index];
            if (!relativeNormalFromRotations(reference.rotations[index], rCurrent, n))
                return {};
            if (n[2] < settings.minimumAbsNz) {
                allRegular = false;
                continue;
            }
            ++regularCount;
            const double bu = -weight * (settings.spacingXMm / 1000.0) * n[0] / n[2];
            const double bv = -weight * (settings.spacingYMm / 1000.0) * n[1] / n[2];
            for (int i = 0; i < ControlCount; ++i)
                rhs[i] += slopeU[index][i] * bu + slopeV[index][i] * bv;
        }
        if (regularCount == 0)
            return {};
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
    std::unique_ptr<ReferenceState> reference(new ReferenceState);
    if (!m_solver->extractReference(flattenFrame(frame), *reference))
        return false;
    m_reference = std::move(reference);
    return true;
}

NodeDofs ImuBSplineIFE::calculateFrameDofs(const core::ImuFrame &frame) const {
    return calculateDofs(flattenFrame(frame));
}

NodeDofs ImuBSplineIFE::calculateDofs(const Strain &measurements) const {
    if (!m_reference)
        return {};
    return m_solver->fitRelative(*m_reference, measurements);
}

core::CompiledDeformationModelPtr ImuBSplineIFE::compileModelWeights(
    const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const {
    if (!m_solver->valid)
        return nullptr;
    const auto &s = m_solver->settings;
    return detail::compileWeights(model, IFEId(), modelRevision, configurationRevision, ControlCount, 9,
        [&](const Point3D &p, auto add, Displacement &) {
            const double u = sampleCoordinate(p.x, s.firstSensorXMm, s.spacingXMm);
            const double v = sampleCoordinate(p.y, s.firstSensorYMm, s.spacingYMm);
            if (!insideDomain(u, v))
                return false;
            const int pu = std::min(PatchesX - 1, int(u / 2));
            const int pv = std::min(PatchesY - 1, int(v / 2));
            const auto row = patchTensorRow(pu, pv, quadBasis2(u - 2 * pu).value,
                                            quadBasis2(v - 2 * pv).value);
            for (uint32_t i = 0; i < row.size(); ++i)
                add(i, 0, 0, 1000 * row[i]);
            return true;
        });
}

Displacement ImuBSplineIFE::calculateDisplacement(const Point3D &point, const NodeDofs &dofs) const {
    const auto &settings = m_solver->settings;
    const double u = sampleCoordinate(point.x, settings.firstSensorXMm, settings.spacingXMm);
    const double v = sampleCoordinate(point.y, settings.firstSensorYMm, settings.spacingYMm);
    if (dofs.size() != ControlCount || !insideDomain(u, v))
        return {{0.0, 0.0, std::numeric_limits<double>::quiet_NaN()}};

    const int pu = std::max(0, std::min(PatchesX - 1, int(std::floor(u / 2.0))));
    const int pv = std::max(0, std::min(PatchesY - 1, int(std::floor(v / 2.0))));
    const double ul = u - 2.0 * double(pu);
    const double vl = v - 2.0 * double(pv);
    const auto bu = quadBasis2(ul).value;
    const auto bv = quadBasis2(vl).value;
    double dz = 0.0;
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            dz += dofs[size_t((pu + i) + ControlsX * (pv + j))] * bu[i] * bv[j];
    return {{0.0, 0.0, dz}};
}

} // namespace Calculation
} // namespace fosd
