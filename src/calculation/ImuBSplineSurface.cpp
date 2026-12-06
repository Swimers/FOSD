#include "ImuBSplineSurface.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace fosd {
namespace Calculation {
namespace {

constexpr int SensorsX = 4;
constexpr int SensorsY = 2;
constexpr int ControlsX = 4;
constexpr double OriginX = 50.0;
constexpr double OriginY = 110.0;
constexpr double Spacing = 200.0;
constexpr double MinimumNz = 0.10;
static_assert(SensorsX * SensorsY == core::ImuCount, "Expected eight IMU addresses");

using Row = ImuBSplineSurface::ControlHeights;
constexpr int Anchor = std::tuple_size<Row>::value;
constexpr int SystemSize = Anchor + 1;
using Vector = std::array<double, SystemSize>;
using Matrix = std::array<Vector, SystemSize>;
using Tuple = std::array<double, 3>;

struct Basis {
    Tuple values;
    Tuple derivatives;
};

Basis basis(double t) {
    const double s = t * 0.5;
    return {{0.5 * (1.0 - s) * (1.0 - s), 0.5 + s * (1.0 - s), 0.5 * s * s},
            {0.5 * (s - 1.0), 0.5 - s, 0.5 * s}};
}

Row tensor(int patch, const Tuple &x, const Tuple &y) {
    Row row{};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            row[j * ControlsX + patch + i] = x[i] * y[j];
    return row;
}

void accumulate(Matrix &matrix, const Row &row) {
    for (int i = 0; i < Anchor; ++i)
        for (int j = 0; j < Anchor; ++j)
            matrix[i][j] += row[i] * row[j];
}

Matrix anchoredMatrix() {
    Matrix matrix{};
    const auto corner = tensor(0, basis(0.0).values, basis(0.0).values);
    for (int i = 0; i < Anchor; ++i)
        matrix[i][Anchor] = matrix[Anchor][i] = corner[i];
    return matrix;
}

// Use partial pivoting for the small, indefinite constrained least-squares system.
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
    for (int i = 0; i < core::ImuCount; ++i) {
        const int column = i % SensorsX;
        const int patch = column / 2;
        const auto x = basis(0.5 + column % 2);
        const auto y = basis(0.5 + i / SensorsX);
        rows[i] = {tensor(patch, x.derivatives, y.values), tensor(patch, x.values, y.derivatives)};
    }
    return rows;
}

bool upwardNormal(const core::ImuQuaternionSample &sample, Tuple &normal) {
    const auto &q = sample.quaternionWxyz;
    const double length = std::sqrt(std::inner_product(q.begin(), q.end(), q.begin(), 0.0));
    if (!std::isfinite(length) || length <= 1e-8)
        return false;
    const double w = q[0] / length, x = q[1] / length, y = q[2] / length, z = q[3] / length;
    // Third column of the body-to-world rotation matrix.
    normal = {{2.0 * (x * z + y * w), 2.0 * (y * z - x * w), 1.0 - 2.0 * (x * x + y * y)}};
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
                           const ImuMountingOrder &order) {
    if (!order.isValid())
        return false;
    static const auto rows = buildSensorRows();
    static const SurfaceSystem regularSystem([] {
        auto matrix = anchoredMatrix();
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
    for (int i = 0; i < core::ImuCount; ++i) {
        const auto &n = normals[i];
        if (n[2] < MinimumNz) {
            allRegular = false;
            continue;
        }
        const double du = -Spacing * n[0] / n[2];
        const double dv = -Spacing * n[1] / n[2];
        for (int j = 0; j < Anchor; ++j)
            rhs[j] += rows[i].du[j] * du + rows[i].dv[j] * dv;
    }
    if (allRegular)
        return regularSystem.solve(rhs, heightsMm);

    auto matrix = anchoredMatrix();
    for (int i = 0; i < core::ImuCount; ++i) {
        const auto &n = normals[i];
        const auto &row = rows[i];
        if (n[2] >= MinimumNz) {
            accumulate(matrix, row.du);
            accumulate(matrix, row.dv);
        } else {
            // At near-vertical surfaces, constrain the slope ratio without dividing by nz.
            Row tangent{};
            for (int j = 0; j < Anchor; ++j)
                tangent[j] = n[1] * row.du[j] - n[0] * row.dv[j];
            accumulate(matrix, tangent);
        }
    }
    return SurfaceSystem(matrix).solve(rhs, heightsMm);
}

double ImuBSplineSurface::heightMm(double xMm, double yMm, const ControlHeights &heightsMm) {
    if (!containsXY(xMm, yMm))
        return std::numeric_limits<double>::quiet_NaN();
    const double u = (xMm - OriginX) / Spacing;
    const double v = (yMm - OriginY) / Spacing;
    const int patch = u < 2.0 ? 0 : 1;
    const auto weights = tensor(patch, basis(u - 2.0 * patch).values, basis(v).values);
    return std::inner_product(weights.begin(), weights.end(), heightsMm.begin(), 0.0);
}

} // namespace Calculation
} // namespace fosd
