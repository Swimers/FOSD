#include "ImuBSplineSurface.h"
#include "calculation/WeightCompiler.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace fosd {
namespace Calculation {
namespace {

constexpr int SensorsX = 4;
constexpr int SensorsY = 2;
constexpr int PatchesX = SensorsX / 2;
constexpr int PatchesY = SensorsY / 2;
constexpr int ControlsX = PatchesX + 2;
constexpr int ControlsY = PatchesY + 2;
constexpr double OriginX = 50.0;
constexpr double OriginY = 110.0;
constexpr double Spacing = 200.0;
constexpr double MinimumNz = 0.10;
static_assert(SensorsX * SensorsY == core::ImuCount, "Expected eight IMU addresses");
static_assert(ControlsX * ControlsY == 12, "Paper uniform bi-quadratic B-spline uses 12 controls");

using Row = ImuBSplineSurface::ControlHeights;
constexpr int Anchor = std::tuple_size<Row>::value;
constexpr int SystemSize = Anchor + 1;
using Vector = std::array<double, SystemSize>;
using Matrix = std::array<Vector, SystemSize>;
using Tuple = std::array<double, 3>;

struct QuadBasis {
    Tuple values{};
    Tuple derivatives{};
    Tuple second{};
};

// Yamaura et al. (CAD 63, 2015), Sec. 3.1--3.4 uniform quadratic basis on t in [0, 2].
QuadBasis quadBasis2(double t) {
    QuadBasis out;
    out.values = {{0.5 - 0.5 * t + 0.125 * t * t, 0.5 + 0.5 * t - 0.25 * t * t, 0.125 * t * t}};
    out.derivatives = {{-0.5 + 0.25 * t, 0.5 - 0.5 * t, 0.25 * t}};
    out.second = {{0.25, -0.5, 0.25}};
    return out;
}

Row patchTensor(int pu, int pv, const Tuple &x, const Tuple &y) {
    Row row{};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            row[(pv + j) * ControlsX + (pu + i)] = x[i] * y[j];
    return row;
}

void accumulate(Matrix &matrix, const Row &row, double weight = 1.0) {
    for (int i = 0; i < Anchor; ++i)
        for (int j = 0; j < Anchor; ++j)
            matrix[i][j] += weight * row[i] * row[j];
}

Matrix anchoredMatrix(double lambda) {
    Matrix matrix{};
    // Paper Sec. 3.2: h(0, 0) = (h00 + h10 + h01 + h11) / 4 = z0 = 0.
    for (int index : {0, 1, ControlsX, ControlsX + 1})
        matrix[index][Anchor] = matrix[Anchor][index] = 1.0;

    if (lambda > 0.0) {
        const double g = std::sqrt(3.0 / 5.0);
        const std::array<double, 3> nodes{{-g, 0.0, g}};
        const std::array<double, 3> weights{{5.0 / 9.0, 8.0 / 9.0, 5.0 / 9.0}};
        for (int pv = 0; pv < PatchesY; ++pv) {
            for (int pu = 0; pu < PatchesX; ++pu) {
                for (int iv = 0; iv < 3; ++iv) {
                    const auto by = quadBasis2(1.0 + nodes[iv]);
                    for (int iu = 0; iu < 3; ++iu) {
                        const auto bx = quadBasis2(1.0 + nodes[iu]);
                        const double w = lambda * weights[iu] * weights[iv];
                        accumulate(matrix, patchTensor(pu, pv, bx.second, by.values), w);
                        accumulate(matrix, patchTensor(pu, pv, bx.derivatives, by.derivatives),
                                   2.0 * w);
                        accumulate(matrix, patchTensor(pu, pv, bx.values, by.second), w);
                    }
                }
            }
        }
    }
    return matrix;
}

class SurfaceSystem {
public:
    explicit SurfaceSystem(const Matrix &matrix) : m_lu(matrix) {
        double scale = 0.0;
        for (const auto &row : matrix)
            for (double entry : row)
                scale = std::max(scale, std::abs(entry));
        const double tolerance = SystemSize * std::numeric_limits<double>::epsilon() * scale;
        std::iota(m_order.begin(), m_order.end(), 0);
        for (int col = 0; col < SystemSize; ++col) {
            int pivot = col;
            for (int row = col + 1; row < SystemSize; ++row)
                if (std::abs(m_lu[row][col]) > std::abs(m_lu[pivot][col]))
                    pivot = row;
            if (std::abs(m_lu[pivot][col]) <= tolerance)
                return;
            std::swap(m_lu[pivot], m_lu[col]);
            std::swap(m_order[pivot], m_order[col]);
            for (int row = col + 1; row < SystemSize; ++row) {
                const double multiplier = m_lu[row][col] / m_lu[col][col];
                m_lu[row][col] = multiplier;
                for (int j = col + 1; j < SystemSize; ++j)
                    m_lu[row][j] -= multiplier * m_lu[col][j];
            }
        }
        m_valid = true;
    }

    bool solve(const Vector &rhs, Row &heights) const {
        if (!m_valid)
            return false;
        Vector solution{};
        for (int i = 0; i < SystemSize; ++i) {
            solution[i] = rhs[m_order[i]];
            for (int j = 0; j < i; ++j)
                solution[i] -= m_lu[i][j] * solution[j];
        }
        for (int i = SystemSize - 1; i >= 0; --i) {
            for (int j = i + 1; j < SystemSize; ++j)
                solution[i] -= m_lu[i][j] * solution[j];
            solution[i] /= m_lu[i][i];
            if (!std::isfinite(solution[i]))
                return false;
        }
        std::copy_n(solution.begin(), heights.size(), heights.begin());
        return true;
    }

private:
    Matrix m_lu;
    std::array<int, SystemSize> m_order{};
    bool m_valid = false;
};

struct SensorRows {
    Row du;
    Row dv;
};

std::array<SensorRows, core::ImuCount> buildSensorRows() {
    std::array<SensorRows, core::ImuCount> rows{};
    for (int index = 0; index < core::ImuCount; ++index) {
        const int ix = index % SensorsX;
        const int iy = index / SensorsX;
        const int pu = ix / 2;
        const int pv = iy / 2;
        const auto x = quadBasis2(0.5 + double(ix % 2));
        const auto y = quadBasis2(0.5 + double(iy % 2));
        rows[index] = {patchTensor(pu, pv, x.derivatives, y.values),
                       patchTensor(pu, pv, x.values, y.derivatives)};
    }
    return rows;
}

// Matches MATLAB absoluteNormal(q, "bodyToWorld"): n = R * [0; 0; 1], normalized with n(3) >= 0.
bool upwardNormal(const core::ImuQuaternionSample &sample, Tuple &normal) {
    const auto &q = sample.quaternionWxyz;
    double lengthSquared = 0.0;
    for (double component : q) {
        if (!std::isfinite(component))
            return false;
        lengthSquared += component * component;
    }
    const double length = std::sqrt(lengthSquared);
    if (!std::isfinite(length) || length <= 1e-8)
        return false;
    const double w = q[0] / length, x = q[1] / length, y = q[2] / length, z = q[3] / length;
    normal = {{2.0 * (x * z + y * w), 2.0 * (y * z - x * w), 1.0 - 2.0 * (x * x + y * y)}};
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

bool ImuBSplineSurface::containsXY(double xMm, double yMm) {
    return xMm >= OriginX && xMm <= OriginX + SensorsX * Spacing &&
           yMm >= OriginY && yMm <= OriginY + SensorsY * Spacing;
}

bool ImuBSplineSurface::fit(const core::ImuFrame &frame, ControlHeights &heightsMm,
                            const ImuMountingOrder &order, double lambda) {
    if (!order.isValid() || !std::isfinite(lambda) || lambda < 0.0)
        return false;
    static const auto rows = buildSensorRows();
    static const SurfaceSystem zeroLambdaRegularSystem([] {
        auto matrix = anchoredMatrix(0.0);
        for (const auto &row : rows) {
            accumulate(matrix, row.du);
            accumulate(matrix, row.dv);
        }
        return matrix;
    }());

    std::array<int, core::ImuCount> positionByAddress{};
    for (int position = 0; position < core::ImuCount; ++position)
        positionByAddress[order.sensorAddresses[position] - core::ImuFirstAddress] = position;
    std::array<Tuple, core::ImuCount> normals{};
    std::array<bool, core::ImuCount> seen{};
    for (const auto &sample : frame.samples) {
        const int index = sample.address - core::ImuFirstAddress;
        if (index < 0 || index >= core::ImuCount || seen[index] ||
            !upwardNormal(sample, normals[positionByAddress[index]]))
            return false;
        seen[index] = true;
    }

    Vector rhs{};
    bool allRegular = true;
    int regularCount = 0;
    for (int i = 0; i < core::ImuCount; ++i) {
        const auto &n = normals[i];
        if (n[2] < MinimumNz) {
            allRegular = false;
            continue;
        }
        ++regularCount;
        const double du = -Spacing * n[0] / n[2];
        const double dv = -Spacing * n[1] / n[2];
        for (int j = 0; j < Anchor; ++j)
            rhs[j] += rows[i].du[j] * du + rows[i].dv[j] * dv;
    }
    if (regularCount == 0)
        return false;
    if (allRegular && lambda == 0.0)
        return zeroLambdaRegularSystem.solve(rhs, heightsMm);

    auto matrix = anchoredMatrix(lambda);
    for (int i = 0; i < core::ImuCount; ++i) {
        const auto &n = normals[i];
        const auto &row = rows[i];
        if (n[2] >= MinimumNz) {
            accumulate(matrix, row.du);
            accumulate(matrix, row.dv);
        } else {
            // Paper Eq. (17): at near-vertical surfaces, constrain slope ratio without dividing by nz.
            Row tangent{};
            for (int j = 0; j < Anchor; ++j)
                tangent[j] = n[1] * row.du[j] - n[0] * row.dv[j];
            accumulate(matrix, tangent);
        }
    }
    return SurfaceSystem(matrix).solve(rhs, heightsMm);
}

core::CompiledDeformationModelPtr ImuBSplineSurface::compileModelWeights(
    const core::ModelData &model, quint64 modelRevision, quint64 configurationRevision) {
    return detail::compileWeights(model, QStringLiteral("IMU.BSpline.Surface"), modelRevision,
        configurationRevision, Anchor, 9, [](const Point3D &p, auto add, Displacement &offset) {
            if (!containsXY(p.x, p.y))
                return false;
            offset = {p.x, p.y, 0};
            const double u = (p.x - OriginX) / Spacing;
            const double v = (p.y - OriginY) / Spacing;
            const int pu = std::min(PatchesX - 1, int(u / 2));
            const int pv = std::min(PatchesY - 1, int(v / 2));
            const auto row = patchTensor(pu, pv, quadBasis2(u - 2 * pu).values,
                                         quadBasis2(v - 2 * pv).values);
            for (uint32_t i = 0; i < row.size(); ++i)
                add(i, 0, 0, row[i]);
            return true;
        }, core::GeometrySource::SurfacePositions);
}

double ImuBSplineSurface::heightMm(double xMm, double yMm, const ControlHeights &heightsMm) {
    if (!containsXY(xMm, yMm))
        return std::numeric_limits<double>::quiet_NaN();
    const double u = (xMm - OriginX) / Spacing;
    const double v = (yMm - OriginY) / Spacing;
    const int pu = std::max(0, std::min(PatchesX - 1, int(std::floor(u / 2.0))));
    const int pv = std::max(0, std::min(PatchesY - 1, int(std::floor(v / 2.0))));
    const auto bx = quadBasis2(u - 2.0 * double(pu)).values;
    const auto by = quadBasis2(v - 2.0 * double(pv)).values;
    double z = 0.0;
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            z += heightsMm[size_t((pv + j) * ControlsX + (pu + i))] * bx[i] * by[j];
    return z;
}

} // namespace Calculation
} // namespace fosd
