#include "YzxFiveIFE.h"
#include "calculation/WeightCompiler.h"
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <limits>

namespace fosd {
namespace Calculation {
namespace {
constexpr double L = 900., radius = 10., slope = .0138, nu = .3;
constexpr double pi = 3.14159265358979323846, height = 897.927, halfSpan = 898.89 / 2;
constexpr double root = .86602540378443864676;
constexpr double c[] = {1, .5, -.5, -1, -.5, .5};
constexpr double s[] = {0, root, root, 0, -root, -root};
using Row = std::vector<double>;

// QR with Givens rotations on [A | multiple right hand sides]. Avoid the
// condition-number squaring of normal equations and explicit matrix inversion.
bool solve(Matrix &a, int n, Matrix &result) {
    const int cols = int(a.front().size()), rows = int(a.size());
    for (int j = 0; j < n; ++j) {
        for (int k = j + 1; k < rows; ++k) {
            if (a[k][j] == 0.)
                continue;
            double norm = std::hypot(a[j][j], a[k][j]);
            double u = a[j][j] / norm, v = a[k][j] / norm;
            for (int l = j; l < cols; ++l) {
                const double top = a[j][l], bot = a[k][l];
                a[j][l] = u * top + v * bot;
                a[k][l] = u * bot - v * top;
            }
        }
        if (!std::isfinite(a[j][j]) || std::abs(a[j][j]) < 1e-11)
            return false;
    }
    result.assign(n, Row(cols - n));
    for (int j = n - 1; j >= 0; --j)
        for (int k = n; k < cols; ++k) {
            double value = a[j][k];
            for (int l = j + 1; l < n; ++l)
                value -= a[j][l] * result[l][k - n];
            result[j][k - n] = value / a[j][j];
            if (!std::isfinite(result[j][k - n]))
                return false;
        }
    return true;
}

Matrix strainMatrix(double t) {
    Matrix b(6, Row(14));
    b[0][0] = b[3][2] = b[4][1] = b[5][3] = -1 / L;
    b[0][6] = b[3][8] = b[4][7] = b[5][9] = 1 / L;
    b[1][4] = (2 * t - 1) / L;
    b[1][10] = (2 * t + 1) / L;
    b[1][12] = -4 * t / L;
    b[2][5] = (1 - 2 * t) / L;
    b[2][11] = (-2 * t - 1) / L;
    b[2][13] = 4 * t / L;
    b[3][4] = b[3][10] = 1. / 6;
    b[3][12] = 2. / 3;
    b[4][5] = b[4][11] = -1. / 6;
    b[4][13] = -2. / 3;
    return b;
}

bool finiteArray(const QJsonArray &a, int size) {
    if (a.size() != size)
        return false;
    for (const auto &v : a)
        if (!v.isDouble() || !std::isfinite(v.toDouble()))
            return false;
    return true;
}
} // namespace

YzxFiveIFE::YzxFiveIFE(const QJsonObject &geo) {
    const auto beta = geo["beta"].toArray(), pos = geo["sensorPos"].toArray();
    const auto stations = geo["sectionX"].toArray();
    if (!finiteArray(beta, 6) || pos.size() != 5 || stations.size() != 5)
        return;

    // Stack 5 x 6 stations x 6 components. Keep the ten interior rotations in
    // this solve: algebraically equivalent to Schur elimination and recovery.
    constexpr int freeCount = 24 + 10;
    Matrix system;
    for (int i = 0; i < 5; ++i) {
        const auto p = pos[i].toArray(), x = stations[i].toArray();
        if (p.size() != 6 || !finiteArray(x, 6))
            return;
        Matrix observation, q;
        for (int j = 0; j < 6; ++j) {
            const auto xyz = p[j].toArray();
            if (!finiteArray(xyz, 3) || xyz[0].toDouble() < 0 || xyz[0].toDouble() > L ||
                x[j].toDouble() < 0 || x[j].toDouble() > L ||
                std::hypot(xyz[1].toDouble(), xyz[2].toDouble()) < 1e-8)
                return;
            const double theta = std::atan2(xyz[2].toDouble(), xyz[1].toDouble());
            const double angle = beta[j].toDouble() * pi / 180;
            const double u = std::cos(angle), v = std::sin(angle), h = u * u - nu * v * v;
            const double z = std::sin(theta), y = std::cos(theta), a = slope * xyz[0].toDouble();
            Row row{h,
                    h * radius * z,
                    h * radius * y,
                    u * v * y + a * h * radius * z,
                    -u * v * z + a * h * radius * y,
                    u * v * radius};
            row.resize(12);
            row[j + 6] = 1;
            observation.push_back(row);
        }
        if (!solve(observation, 6, q))
            return;
        for (int j = 0; j < 6; ++j) {
            const double at = x[j].toDouble();
            const auto b = strainMatrix(2 * at / L - 1);
            for (int r = 0; r < 6; ++r) {
                Row row(freeCount + SensorCount);
                for (int end = 0; end < 2; ++end) {
                    int node = i + end;
                    if (node == 0 || node == 5)
                        continue;
                    for (int block = 0; block < 6; block += 3) {
                        const int a = 6 * end + block, g = 6 * (node - 1) + block;
                        row[g] = c[i] * b[r][a] - s[i] * b[r][a + 2];
                        row[g + 1] = b[r][a + 1];
                        row[g + 2] = s[i] * b[r][a] + c[i] * b[r][a + 2];
                    }
                }
                row[24 + 2 * i] = b[r][12];
                row[25 + 2 * i] = b[r][13];
                for (int k = 0; k < 6; ++k)
                    row[freeCount + 6 * i + k] =
                        q[r][k] + ((r == 1 || r == 2) ? slope * at * q[r + 2][k] : 0.);
                system.push_back(row);
            }
        }
    }
    Matrix map;
    if (!solve(system, freeCount, map))
        return;
    m_transfer.assign(DofCount, Row(SensorCount));
    for (int j = 0; j < freeCount; ++j)
        m_transfer[j < 24 ? j + 6 : j + 12] = map[j];
}

NodeDofs YzxFiveIFE::calculateDofs(const Strain &eps) const {
    if (!isValid() || eps.size() != SensorCount)
        return {};
    NodeDofs out(DofCount);
    for (int i = 0; i < DofCount; ++i) {
        for (int j = 0; j < SensorCount; ++j)
            out[i] += m_transfer[i][j] * eps[j];
        if (!std::isfinite(out[i]))
            return {};
    }
    return out;
}

std::array<double, 6> YzxFiveIFE::sampleLocal(int i, double x, const NodeDofs &d) const {
    std::array<double, 6> value{};
    if (i < 0 || i >= 5 || d.size() != DofCount || !std::isfinite(x) || x < 0 || x > L) {
        value.fill(std::numeric_limits<double>::quiet_NaN());
        return value;
    }
    const double t = 2 * x / L - 1, w = L / 24 * (1 - t * t);
    const auto local = [&](int n, int j) {
        const int offset = 6 * n + j;
        if (j % 3 == 0)
            return c[i] * d[offset] + s[i] * d[offset + 2];
        if (j % 3 == 2)
            return -s[i] * d[offset - 2] + c[i] * d[offset];
        return d[offset];
    };
    for (int j = 0; j < 6; ++j) {
        const double a = local(i, j), b = local(i + 1, j);
        if (j < 4) {
            value[j] = ((1 - t) * a + (1 + t) * b) / 2;
        } else {
            const double mid = d[36 + 2 * i + j - 4];
            value[j] = t * (t - 1) * a / 2 + (1 - t * t) * mid + t * (t + 1) * b / 2;
            value[6 - j] += (j == 4 ? w : -w) * ((2 * t - 3) * a - 4 * t * mid + (2 * t + 3) * b);
        }
    }
    return value;
}

core::CompiledDeformationModelPtr YzxFiveIFE::compileModelWeights(
    const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const {
    if (!isValid())
        return nullptr;
    // For fixed geometry the sector projection, crown offsets and centre blend
    // are linear in the DOFs. Unit columns retain the exact mirrored joint rules.
    NodeDofs unit(DofCount, 0.);
    return detail::compileWeights(model, IFEId(), modelRevision, configurationRevision, DofCount, 22,
        [&](const Point3D &p, auto add, Displacement &) {
            for (uint32_t k = 0; k < DofCount; ++k) {
                unit[k] = 1.;
                const auto d = calculateDisplacement(p, unit);
                unit[k] = 0.;
                add(k, 1000 * d[0], 1000 * d[1], 1000 * d[2]);
            }
            return true;
        });
}

Displacement YzxFiveIFE::calculateDisplacement(const Point3D &p, const NodeDofs &d) const {
    if (d.size() != DofCount || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        return {{std::numeric_limits<double>::quiet_NaN(), 0., 0.}};
    if (p.y <= -760.)
        return {{0, 0, 0}};
    // Mirror across the A-B symmetry plane (normal to edges 2 and 5) in XZ.
    // R = [[0.5, root], [root, -0.5]], R^2 = I.
    const double mx = 0.5 * p.x + root * p.z;
    const double mz = root * p.x - 0.5 * p.z;
    // Six hexagonal sectors. Map the physical tube span to the ideal 900 mm
    // element. Hold each end through the fitting gap; the sixth edge is fixed.
    int i = 0;
    double dist = -mz;
    for (int k = 1; k < 6; ++k) {
        double projection = s[k] * mx - c[k] * mz;
        if (projection > dist) {
            i = k;
            dist = projection;
        }
    }
    const double radial = std::min(1., dist / height);
    const double layer = std::min(1., 1 + p.y / 760.);
    Displacement edge{};
    if (i < 5 && radial > 0) {
        double along = (c[i] * mx + s[i] * mz) / radial;
        double x = std::max(0., std::min(L, L * (.5 + along / (2 * halfSpan))));
        const auto a = sampleLocal(i, x, d);
        // Offset of the surface relative to the neutral axis, small rotations.
        const double dy = std::max(-10., std::min(15., p.y));
        // Inside the rim the membrane follows the beam crown, not a point
        // outside the tube cross section. Fade the radial offset at joints.
        const double joint = std::min(1., std::max(0., (halfSpan + 40 - std::abs(along)) / 40));
        const double dz = p.y > 14.1 ? 0. : std::max(-10., std::min(10., height - dist)) * joint;
        double u = a[0] + a[4] * dz - a[5] * dy;
        double v = a[1] - a[3] * dz, w = a[2] + a[3] * dy;
        edge = {{c[i] * u - s[i] * w, v, s[i] * u + c[i] * w}};
    }
    // Visual interpolation only. No independent membrane or lower-layer solve.
    for (int j = 0; j < 3; ++j) {
        double center = (d[6 + j] + d[12 + j] + d[18 + j] + d[24 + j]) / 6;
        edge[j] = layer * (radial * edge[j] + (1 - radial) * center) / 1000.;
    }
    const double dx = 0.5 * edge[0] + root * edge[2];
    const double dz = root * edge[0] - 0.5 * edge[2];
    return {{dx, edge[1], dz}};
}

bool YzxFiveIFE::matchesMesh(const core::MeshGeometry &model, const QJsonObject &g) {
    auto bounds = g["bounds"].toArray();
    if (!model.isValid() || model.isEmpty() || bounds.size() != 2)
        return false;
    for (int end = 0; end < 2; ++end) {
        auto target = bounds[end].toArray();
        if (!finiteArray(target, 3))
            return false;
        for (int j = 0; j < 3; ++j) {
            double value = model.positionsMm.front()[j];
            for (const auto &p : model.positionsMm) {
                if (!std::isfinite(p[j]))
                    return false;
                value = end ? std::max(value, p[j]) : std::min(value, p[j]);
            }
            if (std::abs(value - target[j].toDouble()) > .05)
                return false;
        }
    }
    return true;
}

Strain YzxFiveIFE::wavelengths(const core::WavelengthFrame &frame, QVector<int> *indices) {
    Strain out(SensorCount);
    if (frame.recordCount != frame.records.size())
        return {};
    if (indices)
        indices->fill(-1, SensorCount);
    for (int j = 0; j < frame.records.size(); ++j) {
        const auto &v = frame.records[j];
        // SerialWavelengthParser and JCS expose one-based IDs, unlike the
        // original CH0_S0 text. Use keys, never the packet's iteration order.
        if (!(v.channel % 2) || v.channel > 9 || v.sensor < 1 || v.sensor > 6)
            continue;
        int i = 6 * (v.channel / 2) + v.sensor - 1;
        if (out[i] != 0 || !std::isfinite(v.wavelength) || v.wavelength <= 0)
            return {};
        out[i] = v.wavelength;
        if (indices)
            (*indices)[i] = j;
    }
    if (std::find(out.begin(), out.end(), 0.) != out.end())
        return {};
    return out;
}

Strain YzxFiveIFE::directional(const Strain &values, const Strain &reference) {
    if (values.size() != SensorCount || reference.size() != SensorCount)
        return {};
    Strain result(SensorCount);
    for (int i = 0; i < SensorCount; ++i) {
        if (!std::isfinite(values[i]) || !std::isfinite(reference[i]) || values[i] <= 0 ||
            reference[i] <= 0)
            return {};
        result[i] = (values[i] - reference[i]) / (reference[i] * .78);
    }
    return result;
}
} // namespace Calculation
} // namespace fosd
