#include "ImuMembraneIFE.h"
#include "calculation/WeightCompiler.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace fosd {
namespace Calculation {
namespace {

constexpr int SensorCountX = 4;
constexpr int SensorCountY = 2;
constexpr int NodeCount = 18;
constexpr int FreeNodeCount = NodeCount - 1;
constexpr int FreeVarCount = FreeNodeCount * 3;
constexpr int MetricPointCount = 54;
constexpr int Q8ElementCount = 3;
constexpr int Q8SharedEdgeCount = Q8ElementCount - 1;
constexpr int Q8SmoothPointCount = Q8SharedEdgeCount * 3;
constexpr int QuaternionSize = 4;
constexpr double Pi = 3.14159265358979323846;

static_assert(SensorCountX * SensorCountY == core::ImuCount, "Expected a 4x2 IMU grid");

using Vec3 = std::array<double, 3>;
using Mat3 = std::array<Vec3, 3>;
using BasisRow = std::array<double, NodeCount>;
using NodeMatrix = std::array<Vec3, NodeCount>;

double deg2rad(double deg) {
    return deg * (Pi / 180.0);
}

double vecNorm(const Vec3 &v) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

Vec3 crossVec(const Vec3 &a, const Vec3 &b) {
    return {{a[1] * b[2] - a[2] * b[1],
             a[2] * b[0] - a[0] * b[2],
             a[0] * b[1] - a[1] * b[0]}};
}

double dotVec(const Vec3 &a, const Vec3 &b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Mat3 transposeMat(const Mat3 &m) {
    return {{{{m[0][0], m[1][0], m[2][0]}},
             {{m[0][1], m[1][1], m[2][1]}},
             {{m[0][2], m[1][2], m[2][2]}}}};
}

Mat3 multiplyMat(const Mat3 &a, const Mat3 &b) {
    Mat3 out{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
        }
    }
    return out;
}

bool rotationFromQuaternionWxyz(const double *q, Mat3 &rotm) {
    double magSq = 0.0;
    for (int i = 0; i < QuaternionSize; ++i) {
        if (!std::isfinite(q[i]))
            return false;
        magSq += q[i] * q[i];
    }
    const double mag = std::sqrt(magSq);
    if (!std::isfinite(mag) || mag <= 1e-8)
        return false;
    const double w = q[0] / mag, x = q[1] / mag, y = q[2] / mag, z = q[3] / mag;
    rotm = {{{{1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w)}},
             {{2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w)}},
             {{2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y)}}}};
    return true;
}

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

bool validateAddresses(const std::array<int, core::ImuCount> &addresses) {
    std::array<bool, core::ImuCount> seen{};
    for (int addr : addresses) {
        if (addr < core::ImuFirstAddress || addr > core::ImuLastAddress ||
            seen[addr - core::ImuFirstAddress])
            return false;
        seen[addr - core::ImuFirstAddress] = true;
    }
    return true;
}

// Matches MATLAB meanHeading(R): circular mean of atan2(R(2,1,:), R(1,1,:)).
double meanHeading(const std::array<Mat3, core::ImuCount> &frames) {
    double s = 0.0;
    double c = 0.0;
    for (const auto &R : frames) {
        const double angle = std::atan2(R[1][0], R[0][0]);
        s += std::sin(angle);
        c += std::cos(angle);
    }
    return std::atan2(s / core::ImuCount, c / core::ImuCount);
}

Mat3 frameFromTangents(const Vec3 &ru, const Vec3 &rv) {
    const double nru = std::max(vecNorm(ru), 1e-12);
    const Vec3 t1{{ru[0] / nru, ru[1] / nru, ru[2] / nru}};
    Vec3 n = crossVec(ru, rv);
    const double nn = std::max(vecNorm(n), 1e-12);
    n = {{n[0] / nn, n[1] / nn, n[2] / nn}};
    const Vec3 t2 = crossVec(n, t1);
    return {{{{t1[0], t2[0], n[0]}},
             {{t1[1], t2[1], n[1]}},
             {{t1[2], t2[2], n[2]}}}};
}

template <size_t N>
void lagrangeBasis(double x, const std::array<double, N> &xn,
                   std::array<double, N> &L, std::array<double, N> &dL) {
    L.fill(1.0);
    dL.fill(0.0);
    for (size_t i = 0; i < N; ++i) {
        for (size_t j = 0; j < N; ++j) {
            if (j != i)
                L[i] *= (x - xn[j]) / (xn[i] - xn[j]);
        }
        for (size_t m = 0; m < N; ++m) {
            if (m == i)
                continue;
            double term = 1.0 / (xn[i] - xn[m]);
            for (size_t j = 0; j < N; ++j) {
                if (j != i && j != m)
                    term *= (x - xn[j]) / (xn[i] - xn[j]);
            }
            dL[i] += term;
        }
    }
}

void q8Shape(double x, double y,
             std::array<double, 8> &N,
             std::array<double, 8> &Nx,
             std::array<double, 8> &Ny) {
    N = {{-0.25 * (1.0 - x) * (1.0 - y) * (1.0 + x + y),
          -0.25 * (1.0 + x) * (1.0 - y) * (1.0 - x + y),
          -0.25 * (1.0 + x) * (1.0 + y) * (1.0 - x - y),
          -0.25 * (1.0 - x) * (1.0 + y) * (1.0 + x - y),
          0.5 * (1.0 - x * x) * (1.0 - y),
          0.5 * (1.0 + x) * (1.0 - y * y),
          0.5 * (1.0 - x * x) * (1.0 + y),
          0.5 * (1.0 - x) * (1.0 - y * y)}};
    Nx = {{0.25 * (1.0 - y) * (2.0 * x + y),
           0.25 * (1.0 - y) * (2.0 * x - y),
           0.25 * (1.0 + y) * (2.0 * x + y),
           0.25 * (1.0 + y) * (2.0 * x - y),
           -x * (1.0 - y),
           0.5 * (1.0 - y * y),
           -x * (1.0 + y),
           -0.5 * (1.0 - y * y)}};
    Ny = {{0.25 * (1.0 - x) * (x + 2.0 * y),
           0.25 * (1.0 + x) * (2.0 * y - x),
           0.25 * (1.0 + x) * (x + 2.0 * y),
           0.25 * (1.0 - x) * (2.0 * y - x),
           -0.5 * (1.0 - x * x),
           -(1.0 + x) * y,
           0.5 * (1.0 - x * x),
           -(1.0 - x) * y}};
}

// Solves A * x = b for dense N x N system using Gaussian elimination with partial pivoting.
bool solveLinearSystem(int n, std::vector<double> &A, std::vector<double> &b,
                       std::vector<double> &x) {
    x.assign(size_t(n), 0.0);
    for (int col = 0; col < n; ++col) {
        int pivot = col;
        double maxVal = std::abs(A[size_t(col * n + col)]);
        for (int row = col + 1; row < n; ++row) {
            const double val = std::abs(A[size_t(row * n + col)]);
            if (val > maxVal) {
                maxVal = val;
                pivot = row;
            }
        }
        if (!std::isfinite(maxVal) || maxVal <= 1e-14)
            return false;
        if (pivot != col) {
            for (int j = col; j < n; ++j)
                std::swap(A[size_t(col * n + j)], A[size_t(pivot * n + j)]);
            std::swap(b[size_t(col)], b[size_t(pivot)]);
        }
        const double diag = A[size_t(col * n + col)];
        for (int row = col + 1; row < n; ++row) {
            const double factor = A[size_t(row * n + col)] / diag;
            A[size_t(row * n + col)] = 0.0;
            for (int j = col + 1; j < n; ++j)
                A[size_t(row * n + j)] -= factor * A[size_t(col * n + j)];
            b[size_t(row)] -= factor * b[size_t(col)];
        }
    }
    for (int i = n - 1; i >= 0; --i) {
        double sum = b[size_t(i)];
        for (int j = i + 1; j < n; ++j)
            sum -= A[size_t(i * n + j)] * x[size_t(j)];
        x[size_t(i)] = sum / A[size_t(i * n + i)];
        if (!std::isfinite(x[size_t(i)]))
            return false;
    }
    return true;
}

Vec3 applyBasis(const BasisRow &row, const NodeMatrix &nodes) {
    Vec3 out{{0.0, 0.0, 0.0}};
    for (int i = 0; i < NodeCount; ++i) {
        const double w = row[size_t(i)];
        if (w != 0.0) {
            out[0] += w * nodes[size_t(i)][0];
            out[1] += w * nodes[size_t(i)][1];
            out[2] += w * nodes[size_t(i)][2];
        }
    }
    return out;
}

} // namespace

struct ImuMembraneIFE::ReferenceState {
    std::array<Mat3, core::ImuCount> rotations{};
};

struct ImuMembraneIFE::Solver {
    explicit Solver(const Settings &s) : settings(s) {
        if (!std::isfinite(s.minXMm) || !std::isfinite(s.maxXMm) || s.maxXMm <= s.minXMm ||
            !std::isfinite(s.minYMm) || !std::isfinite(s.maxYMm) || s.maxYMm <= s.minYMm ||
            !(s.minimumNz > 0.0 && s.minimumNz <= 1.0) ||
            !(s.yawToleranceDeg > 0.0 && std::isfinite(s.yawToleranceDeg)) ||
            !std::isfinite(s.wNormal) || s.wNormal <= 0.0 ||
            !std::isfinite(s.wTinyReg) || s.wTinyReg < 0.0 ||
            s.maxIterations <= 0 ||
            !validateAddresses(s.sensorAddresses))
            return;

        x0 = s.minXMm * 0.1;
        x1 = s.maxXMm * 0.1;
        y0 = s.minYMm * 0.1;
        y1 = s.maxYMm * 0.1;
        lx = x1 - x0;
        ly = y1 - y0;
        wMetric = s.wMetric > 0.0 ? s.wMetric : 2.0 * std::sqrt(double(MetricPointCount) / double(core::ImuCount));
        wQ8Smooth = s.wQ8Smooth > 0.0 ? s.wQ8Smooth : 2.0 * std::sqrt(double(Q8SmoothPointCount) / double(core::ImuCount));
        yawTolRad = deg2rad(s.yawToleranceDeg);

        for (int i = 0; i < core::ImuCount; ++i)
            quaternionOffset[size_t(i)] =
                QuaternionSize * (s.sensorAddresses[size_t(i)] - core::ImuFirstAddress);

        if (s.surfaceType == SurfaceType::Lagrange) {
            for (int i = 0; i < 6; ++i)
                lagX[size_t(i)] = x0 + lx * double(i) / 5.0;
            for (int j = 0; j < 3; ++j)
                lagY[size_t(j)] = y0 + ly * double(j) / 2.0;
            int idx = 0;
            for (int j = 0; j < 3; ++j) {
                for (int i = 0; i < 6; ++i) {
                    referenceNodes[size_t(idx++)] = {{lagX[size_t(i)], lagY[size_t(j)], 0.0}};
                }
            }
        } else {
            // Q8 3x1 mesh matching MATLAB makeQ8Mesh(3, xlim, ylim).
            std::array<double, 7> xv{};
            std::array<double, 3> yv{};
            for (int c = 0; c < 7; ++c)
                xv[size_t(c)] = x0 + lx * double(c) / 6.0;
            for (int r = 0; r < 3; ++r)
                yv[size_t(r)] = y0 + ly * double(r) / 2.0;
            int id[3][7] = {};
            int idx = 0;
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 7; ++c) {
                    if (r == 1 && (c % 2 == 1))
                        continue;
                    id[r][c] = idx;
                    referenceNodes[size_t(idx++)] = {{xv[size_t(c)], yv[size_t(r)], 0.0}};
                }
            }
            for (int e = 0; e < Q8ElementCount; ++e) {
                const int c = 2 * e;
                q8Elements[size_t(e)] = {{id[0][c], id[0][c + 2], id[2][c + 2], id[2][c],
                                          id[0][c + 1], id[1][c + 2], id[2][c + 1], id[1][c]}};
            }
        }

        // Locate unique anchor node P21 = (x0, y0, 0).
        anchorIndex = -1;
        for (int i = 0; i < NodeCount; ++i) {
            if (std::abs(referenceNodes[size_t(i)][0] - x0) < 1e-10 &&
                std::abs(referenceNodes[size_t(i)][1] - y0) < 1e-10) {
                anchorIndex = i;
                break;
            }
        }
        if (anchorIndex < 0)
            return;
        int fi = 0;
        for (int i = 0; i < NodeCount; ++i) {
            if (i != anchorIndex)
                freeIndices[size_t(fi++)] = i;
        }

        // Sensor positions: top row (y0 + 0.75*ly) then bottom row (y0 + 0.25*ly),
        // X at (0.125, 0.375, 0.625, 0.875) * lx.
        const std::array<double, 4> sx{{x0 + 0.125 * lx, x0 + 0.375 * lx,
                                        x0 + 0.625 * lx, x0 + 0.875 * lx}};
        const std::array<double, 2> sy{{y0 + 0.75 * ly, y0 + 0.25 * ly}};
        int si = 0;
        for (int r = 0; r < SensorCountY; ++r) {
            for (int c = 0; c < SensorCountX; ++c) {
                BasisRow B{};
                evalBasis(sx[size_t(c)], sy[size_t(r)], B, sensorDu[size_t(si)], sensorDv[size_t(si)]);
                ++si;
            }
        }

        // 54 common metric Gauss points: 3x2 subregions x 3x3 Gauss points.
        const double g = std::sqrt(3.0 / 5.0);
        const std::array<double, 3> gp{{-g, 0.0, g}};
        int mi = 0;
        for (int ix = 0; ix < 3; ++ix) {
            const double xa = x0 + lx * double(ix) / 3.0;
            const double xb = x0 + lx * double(ix + 1) / 3.0;
            for (int iy = 0; iy < 2; ++iy) {
                const double ya = y0 + ly * double(iy) / 2.0;
                const double yb = y0 + ly * double(iy + 1) / 2.0;
                for (double a : gp) {
                    for (double b : gp) {
                        const double mx = 0.5 * (xa + xb) + 0.5 * (xb - xa) * a;
                        const double my = 0.5 * (ya + yb) + 0.5 * (yb - ya) * b;
                        BasisRow B{};
                        evalBasis(mx, my, B, metricDu[size_t(mi)], metricDv[size_t(mi)]);
                        ++mi;
                    }
                }
            }
        }

        // Q8 shared edge derivative matrices.
        if (s.surfaceType == SurfaceType::Q8) {
            const double dxElem = lx / double(Q8ElementCount);
            const double dyElem = ly;
            int k = 0;
            for (int e = 0; e < Q8SharedEdgeCount; ++e) {
                for (double eta : gp) {
                    std::array<double, 8> N{}, Nx{}, Ny{};
                    q8Shape(1.0, eta, N, Nx, Ny);
                    const auto &enL = q8Elements[size_t(e)];
                    for (int a = 0; a < 8; ++a) {
                        edgeLu[size_t(k)][size_t(enL[size_t(a)])] = (2.0 / dxElem) * Nx[size_t(a)];
                        edgeLv[size_t(k)][size_t(enL[size_t(a)])] = (2.0 / dyElem) * Ny[size_t(a)];
                    }
                    q8Shape(-1.0, eta, N, Nx, Ny);
                    const auto &enR = q8Elements[size_t(e + 1)];
                    for (int a = 0; a < 8; ++a) {
                        edgeRu[size_t(k)][size_t(enR[size_t(a)])] = (2.0 / dxElem) * Nx[size_t(a)];
                        edgeRv[size_t(k)][size_t(enR[size_t(a)])] = (2.0 / dyElem) * Ny[size_t(a)];
                    }
                    ++k;
                }
            }
        }

        residualCount = core::ImuCount * 3 + 1 + MetricPointCount * 3 + NodeCount * 3;
        if (s.surfaceType == SurfaceType::Q8 && wQ8Smooth > 0.0)
            residualCount += Q8SmoothPointCount * 3;

        valid = true;
    }

    void evalBasis(double x, double y, BasisRow &B, BasisRow &Du, BasisRow &Dv) const {
        B.fill(0.0);
        Du.fill(0.0);
        Dv.fill(0.0);
        if (settings.surfaceType == SurfaceType::Lagrange) {
            std::array<double, 6> Lx{}, dLx{};
            std::array<double, 3> Ly{}, dLy{};
            lagrangeBasis(x, lagX, Lx, dLx);
            lagrangeBasis(y, lagY, Ly, dLy);
            int idx = 0;
            for (int j = 0; j < 3; ++j) {
                for (int i = 0; i < 6; ++i) {
                    B[size_t(idx)] = Ly[size_t(j)] * Lx[size_t(i)];
                    Du[size_t(idx)] = Ly[size_t(j)] * dLx[size_t(i)];
                    Dv[size_t(idx)] = dLy[size_t(j)] * Lx[size_t(i)];
                    ++idx;
                }
            }
        } else {
            const double dxElem = lx / double(Q8ElementCount);
            const double dyElem = ly;
            int e = int(std::floor((x - x0) / lx * double(Q8ElementCount)));
            e = std::min(Q8ElementCount - 1, std::max(0, e));
            const double ex0 = x0 + double(e) * dxElem;
            const double ex1 = x0 + double(e + 1) * dxElem;
            const double xi = 2.0 * (x - 0.5 * (ex0 + ex1)) / dxElem;
            const double eta = 2.0 * (y - 0.5 * (y0 + y1)) / dyElem;
            std::array<double, 8> N{}, Nx{}, Ny{};
            q8Shape(xi, eta, N, Nx, Ny);
            const auto &en = q8Elements[size_t(e)];
            for (int a = 0; a < 8; ++a) {
                B[size_t(en[size_t(a)])] = N[size_t(a)];
                Du[size_t(en[size_t(a)])] = (2.0 / dxElem) * Nx[size_t(a)];
                Dv[size_t(en[size_t(a)])] = (2.0 / dyElem) * Ny[size_t(a)];
            }
        }
    }

    bool extractReference(const Strain &measurements, ReferenceState &out) const {
        if (!valid || measurements.size() != core::ImuCount * QuaternionSize)
            return false;
        for (int i = 0; i < core::ImuCount; ++i) {
            if (!rotationFromQuaternionWxyz(measurements.data() + quaternionOffset[size_t(i)],
                                            out.rotations[size_t(i)]))
                return false;
        }
        return true;
    }

    void unpackFreeVars(const std::vector<double> &x, NodeMatrix &nodes) const {
        nodes[size_t(anchorIndex)] = {{x0, y0, 0.0}};
        for (int i = 0; i < FreeNodeCount; ++i) {
            const int ni = freeIndices[size_t(i)];
            nodes[size_t(ni)] = {{x[size_t(i)],
                                  x[size_t(FreeNodeCount + i)],
                                  x[size_t(2 * FreeNodeCount + i)]}};
        }
    }

    void packFreeVars(const NodeMatrix &nodes, std::vector<double> &x) const {
        x.resize(size_t(FreeVarCount));
        for (int i = 0; i < FreeNodeCount; ++i) {
            const int ni = freeIndices[size_t(i)];
            x[size_t(i)] = nodes[size_t(ni)][0];
            x[size_t(FreeNodeCount + i)] = nodes[size_t(ni)][1];
            x[size_t(2 * FreeNodeCount + i)] = nodes[size_t(ni)][2];
        }
    }

    void evaluateResidual(const std::vector<double> &x,
                          const std::array<Vec3, core::ImuCount> &obsNormal,
                          double obsMeanYaw,
                          std::vector<double> &r) const {
        NodeMatrix nodes{};
        unpackFreeVars(x, nodes);
        r.resize(size_t(residualCount));
        int k = 0;

        // 1. Normal observation residuals + mean yaw soft constraint.
        const double sNormal = settings.wNormal / std::sqrt(double(core::ImuCount));
        std::array<Mat3, core::ImuCount> frames{};
        for (int i = 0; i < core::ImuCount; ++i) {
            const Vec3 ru = applyBasis(sensorDu[size_t(i)], nodes);
            const Vec3 rv = applyBasis(sensorDv[size_t(i)], nodes);
            frames[size_t(i)] = frameFromTangents(ru, rv);
            r[size_t(k++)] = sNormal * (frames[size_t(i)][0][2] - obsNormal[size_t(i)][0]);
            r[size_t(k++)] = sNormal * (frames[size_t(i)][1][2] - obsNormal[size_t(i)][1]);
            r[size_t(k++)] = sNormal * (frames[size_t(i)][2][2] - obsNormal[size_t(i)][2]);
        }
        const double deltaYaw = meanHeading(frames) - obsMeanYaw;
        r[size_t(k++)] = std::atan2(std::sin(deltaYaw), std::cos(deltaYaw)) / yawTolRad;

        // 2. Metric (first fundamental form) constraints at 54 Gauss points.
        const double sMetric = wMetric / std::sqrt(double(MetricPointCount));
        for (int i = 0; i < MetricPointCount; ++i) {
            const Vec3 ru = applyBasis(metricDu[size_t(i)], nodes);
            const Vec3 rv = applyBasis(metricDv[size_t(i)], nodes);
            r[size_t(k++)] = sMetric * (dotVec(ru, ru) - 1.0);
            r[size_t(k++)] = sMetric * (dotVec(rv, rv) - 1.0);
            r[size_t(k++)] = sMetric * dotVec(ru, rv);
        }

        // 3. Weak flat-plane regularization.
        const double sReg = settings.wTinyReg / std::sqrt(double(NodeCount));
        for (int i = 0; i < NodeCount; ++i) {
            r[size_t(k++)] = sReg * (nodes[size_t(i)][0] - referenceNodes[size_t(i)][0]);
            r[size_t(k++)] = sReg * (nodes[size_t(i)][1] - referenceNodes[size_t(i)][1]);
            r[size_t(k++)] = sReg * (nodes[size_t(i)][2] - referenceNodes[size_t(i)][2]);
        }

        // 4. Q8 shared-edge normal continuity smoothness.
        if (settings.surfaceType == SurfaceType::Q8 && wQ8Smooth > 0.0) {
            const double sSmooth = wQ8Smooth / std::sqrt(double(Q8SmoothPointCount));
            for (int i = 0; i < Q8SmoothPointCount; ++i) {
                const Mat3 RL = frameFromTangents(applyBasis(edgeLu[size_t(i)], nodes),
                                                  applyBasis(edgeLv[size_t(i)], nodes));
                const Mat3 RR = frameFromTangents(applyBasis(edgeRu[size_t(i)], nodes),
                                                  applyBasis(edgeRv[size_t(i)], nodes));
                r[size_t(k++)] = sSmooth * (RL[0][2] - RR[0][2]);
                r[size_t(k++)] = sSmooth * (RL[1][2] - RR[1][2]);
                r[size_t(k++)] = sSmooth * (RL[2][2] - RR[2][2]);
            }
        }
    }

    NodeDofs solve(const ReferenceState &reference, const Strain &measurements) const {
        if (!valid || measurements.size() != core::ImuCount * QuaternionSize)
            return {};

        std::array<Mat3, core::ImuCount> calibrated{};
        std::array<Vec3, core::ImuCount> obsNormal{};
        for (int i = 0; i < core::ImuCount; ++i) {
            Mat3 rCur{};
            if (!rotationFromQuaternionWxyz(measurements.data() + quaternionOffset[size_t(i)], rCur))
                return {};
            calibrated[size_t(i)] = multiplyMat(rCur, transposeMat(reference.rotations[size_t(i)]));
            obsNormal[size_t(i)] = {{calibrated[size_t(i)][0][2],
                                     calibrated[size_t(i)][1][2],
                                     calibrated[size_t(i)][2][2]}};
            if (obsNormal[size_t(i)][2] < settings.minimumNz)
                return {};
        }
        const double obsMeanYaw = meanHeading(calibrated);

        std::vector<double> x;
        packFreeVars(referenceNodes, x);
        std::vector<double> r;
        evaluateResidual(x, obsNormal, obsMeanYaw, r);

        const int m = residualCount;
        const int n = FreeVarCount;
        double cost = 0.0;
        for (double v : r)
            cost += v * v;

        double lambda = 1e-3;
        std::vector<double> J(size_t(m * n), 0.0);
        std::vector<double> rPert;
        std::vector<double> xPert;
        std::vector<double> xTrial;
        std::vector<double> rTrial;
        std::vector<double> JtJ(size_t(n * n), 0.0);
        std::vector<double> g(size_t(n), 0.0);
        std::vector<double> A(size_t(n * n), 0.0);
        std::vector<double> rhs(size_t(n), 0.0);
        std::vector<double> step(size_t(n), 0.0);

        for (int iter = 0; iter < settings.maxIterations; ++iter) {
            // Forward finite-difference Jacobian.
            xPert = x;
            for (int j = 0; j < n; ++j) {
                const double h = 1e-6 * std::max(1.0, std::abs(x[size_t(j)]));
                const double orig = xPert[size_t(j)];
                xPert[size_t(j)] = orig + h;
                evaluateResidual(xPert, obsNormal, obsMeanYaw, rPert);
                xPert[size_t(j)] = orig;
                const double invH = 1.0 / h;
                for (int i = 0; i < m; ++i)
                    J[size_t(j * m + i)] = (rPert[size_t(i)] - r[size_t(i)]) * invH;
            }

            // Build normal equations J^T J and -J^T r (column-major J stored by j*m + i).
            std::fill(JtJ.begin(), JtJ.end(), 0.0);
            std::fill(g.begin(), g.end(), 0.0);
            double gradInf = 0.0;
            for (int j = 0; j < n; ++j) {
                double gj = 0.0;
                const double *colJ = &J[size_t(j * m)];
                for (int i = 0; i < m; ++i)
                    gj += colJ[i] * r[size_t(i)];
                g[size_t(j)] = -gj;
                gradInf = std::max(gradInf, std::abs(gj));
                for (int k = j; k < n; ++k) {
                    double s = 0.0;
                    const double *colK = &J[size_t(k * m)];
                    for (int i = 0; i < m; ++i)
                        s += colJ[i] * colK[i];
                    JtJ[size_t(j * n + k)] = s;
                    JtJ[size_t(k * n + j)] = s;
                }
            }
            if (gradInf < 1e-9)
                break;

            bool accepted = false;
            for (int attempt = 0; attempt < 10; ++attempt) {
                A = JtJ;
                for (int j = 0; j < n; ++j) {
                    const double diag = A[size_t(j * n + j)];
                    A[size_t(j * n + j)] = diag + lambda * std::max(diag, 1e-6);
                }
                rhs = g;
                if (!solveLinearSystem(n, A, rhs, step)) {
                    lambda *= 10.0;
                    continue;
                }
                double stepNorm = 0.0;
                xTrial = x;
                for (int j = 0; j < n; ++j) {
                    xTrial[size_t(j)] += step[size_t(j)];
                    stepNorm += step[size_t(j)] * step[size_t(j)];
                }
                stepNorm = std::sqrt(stepNorm);
                if (stepNorm < 1e-9) {
                    accepted = true;
                    break;
                }
                evaluateResidual(xTrial, obsNormal, obsMeanYaw, rTrial);
                double trialCost = 0.0;
                for (double v : rTrial)
                    trialCost += v * v;
                if (std::isfinite(trialCost) && trialCost < cost) {
                    const double relDrop = (cost - trialCost) / std::max(cost, 1e-12);
                    x.swap(xTrial);
                    r.swap(rTrial);
                    cost = trialCost;
                    lambda = std::max(1e-12, lambda * 0.3);
                    accepted = true;
                    if (relDrop < 1e-10)
                        iter = settings.maxIterations;
                    break;
                }
                lambda = std::min(1e10, lambda * 5.0);
            }
            if (!accepted)
                break;
        }

        NodeMatrix fitted{};
        unpackFreeVars(x, fitted);
        NodeDofs dofs(size_t(NodeCount * 3));
        for (int i = 0; i < NodeCount; ++i) {
            if (!std::isfinite(fitted[size_t(i)][0]) ||
                !std::isfinite(fitted[size_t(i)][1]) ||
                !std::isfinite(fitted[size_t(i)][2]))
                return {};
            dofs[size_t(i * 3 + 0)] = fitted[size_t(i)][0];
            dofs[size_t(i * 3 + 1)] = fitted[size_t(i)][1];
            dofs[size_t(i * 3 + 2)] = fitted[size_t(i)][2];
        }
        return dofs;
    }

    const Settings settings;
    bool valid = false;
    double x0 = 0.0, x1 = 100.0, y0 = 0.0, y1 = 100.0;
    double lx = 100.0, ly = 100.0;
    double wMetric = 0.0;
    double wQ8Smooth = 0.0;
    double yawTolRad = 0.0;
    int anchorIndex = -1;
    int residualCount = 0;
    std::array<int, core::ImuCount> quaternionOffset{};
    std::array<int, FreeNodeCount> freeIndices{};
    std::array<double, 6> lagX{};
    std::array<double, 3> lagY{};
    std::array<std::array<int, 8>, Q8ElementCount> q8Elements{};
    NodeMatrix referenceNodes{};
    std::array<BasisRow, core::ImuCount> sensorDu{}, sensorDv{};
    std::array<BasisRow, MetricPointCount> metricDu{}, metricDv{};
    std::array<BasisRow, Q8SmoothPointCount> edgeLu{}, edgeLv{}, edgeRu{}, edgeRv{};
};

ImuMembraneIFE::ImuMembraneIFE(SurfaceType type)
    : ImuMembraneIFE([type] {
          Settings s;
          s.surfaceType = type;
          return s;
      }()) {
}

ImuMembraneIFE::ImuMembraneIFE(const Settings &settings)
    : m_solver(new Solver(settings)) {
}

ImuMembraneIFE::~ImuMembraneIFE() = default;

bool ImuMembraneIFE::Settings::containsXY(double xMm, double yMm) const {
    constexpr double eps = 1e-6;
    return std::isfinite(xMm) && std::isfinite(yMm) &&
           xMm >= minXMm - eps && xMm <= maxXMm + eps &&
           yMm >= minYMm - eps && yMm <= maxYMm + eps;
}

ImuMembraneIFE::SurfaceType ImuMembraneIFE::surfaceType() const {
    return m_solver->settings.surfaceType;
}

QString ImuMembraneIFE::IFEId() const {
    return m_solver->settings.surfaceType == SurfaceType::Lagrange
               ? QStringLiteral("IMU.Lagrange1m")
               : QStringLiteral("IMU.Q81m");
}

bool ImuMembraneIFE::setReferenceFrame(const core::ImuFrame &frame) {
    std::unique_ptr<ReferenceState> reference(new ReferenceState);
    if (!m_solver->extractReference(flattenFrame(frame), *reference))
        return false;
    m_reference = std::move(reference);
    return true;
}

NodeDofs ImuMembraneIFE::calculateFrameDofs(const core::ImuFrame &frame) const {
    return calculateDofs(flattenFrame(frame));
}

NodeDofs ImuMembraneIFE::calculateDofs(const Strain &measurements) const {
    if (!m_reference)
        return {};
    return m_solver->solve(*m_reference, measurements);
}

core::CompiledDeformationModelPtr ImuMembraneIFE::compileModelWeights(
    const core::MeshGeometry &model, quint64 modelRevision, quint64 configurationRevision) const {
    if (!m_solver->valid)
        return nullptr;
    return detail::compileWeights(model, IFEId(), modelRevision, configurationRevision,
        NodeCount * 3, surfaceType() == SurfaceType::Q8 ? 24 : NodeCount * 3,
        [&](const Point3D &p, auto add, Displacement &offset) {
            if (!m_solver->settings.containsXY(p.x, p.y))
                return false;
            const double x = std::clamp(p.x * .1, m_solver->x0, m_solver->x1);
            const double y = std::clamp(p.y * .1, m_solver->y0, m_solver->y1);
            BasisRow basis{}, du{}, dv{};
            m_solver->evalBasis(x, y, basis, du, dv);
            // Nodal coordinates are cm. Preserve the domain tolerance clamp at the edges.
            offset = {-10 * x, -10 * y, -p.z};
            for (uint32_t i = 0; i < NodeCount; ++i) {
                const double w = 10 * basis[i];
                add(3 * i, w, 0, 0);
                add(3 * i + 1, 0, w, 0);
                add(3 * i + 2, 0, 0, w);
            }
            return true;
        });
}

Displacement ImuMembraneIFE::calculateDisplacement(const Point3D &point,
                                                   const NodeDofs &nodeDofs) const {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!m_solver->valid || nodeDofs.size() != size_t(NodeCount * 3) ||
        !m_solver->settings.containsXY(point.x, point.y) || !std::isfinite(point.z))
        return {{nan, nan, nan}};

    const double xCm = std::min(m_solver->x1, std::max(m_solver->x0, point.x * 0.1));
    const double yCm = std::min(m_solver->y1, std::max(m_solver->y0, point.y * 0.1));
    const double zCm = point.z * 0.1;

    BasisRow B{}, Du{}, Dv{};
    m_solver->evalBasis(xCm, yCm, B, Du, Dv);

    NodeMatrix nodes{};
    for (int i = 0; i < NodeCount; ++i) {
        nodes[size_t(i)] = {{nodeDofs[size_t(i * 3 + 0)],
                             nodeDofs[size_t(i * 3 + 1)],
                             nodeDofs[size_t(i * 3 + 2)]}};
    }
    const Vec3 deformed = applyBasis(B, nodes);
    // Convert cm displacement -> metres to match IFrameIFE / publishResult contract.
    return {{(deformed[0] - xCm) * 0.01,
             (deformed[1] - yCm) * 0.01,
             (deformed[2] - zCm) * 0.01}};
}

} // namespace Calculation
} // namespace fosd
