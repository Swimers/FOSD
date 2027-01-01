#include "calculation/CalculationControl.h"
#include "calculation/imu/ImuMembraneIFE.h"
#include "core/models/DeformationResultAccessor.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <cmath>

using namespace fosd;
using namespace fosd::Calculation;

namespace {

constexpr double Pi = 3.14159265358979323846;

std::array<double, 4> quatFromRotY(double angleRad) {
    const double h = 0.5 * angleRad;
    return {{std::cos(h), 0.0, std::sin(h), 0.0}};
}

core::ImuFrame makeFlatFrame(const std::array<int, core::ImuCount> &addresses = {
                                 {0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57}}) {
    core::ImuFrame frame;
    for (int i = 0; i < core::ImuCount; ++i) {
        core::ImuQuaternionSample s;
        s.address = quint8(addresses[size_t(i)]);
        s.quaternionWxyz = {{1.0, 0.0, 0.0, 0.0}};
        frame.samples[size_t(i)] = s;
    }
    return frame;
}

// Analytical inextensible cylindrical bend about Y axis:
// r(s, v) = (R * sin(s/R), v, R * (1 - cos(s/R))), s in [0, 1000] mm.
// Tangent along u is (cos(s/R), 0, sin(s/R)) = RotY(-s/R) * [1, 0, 0].
// Normal is (-sin(s/R), 0, cos(s/R)) = RotY(-s/R) * [0, 0, 1].
core::ImuFrame makeCylindricalBendFrame(double totalAngleDeg,
                                        const std::array<int, core::ImuCount> &addresses = {
                                            {0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57}}) {
    const double thetaTotal = totalAngleDeg * Pi / 180.0;
    const double xs[4] = {125.0, 375.0, 625.0, 875.0};
    core::ImuFrame frame;
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 4; ++c) {
            const int pos = r * 4 + c;
            const double alpha = thetaTotal * (xs[c] / 1000.0);
            core::ImuQuaternionSample s;
            s.address = quint8(addresses[size_t(pos)]);
            s.quaternionWxyz = quatFromRotY(-alpha);
            frame.samples[size_t(pos)] = s;
        }
    }
    return frame;
}

} // namespace

class ImuMembraneTests final : public QObject {
    Q_OBJECT
private slots:
    void stlModelBoundsAndContainsXY() {
        QFile f(QStringLiteral(FOSD_MEMBRANE_STL_PATH));
        QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(f.errorString()));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.size() >= 84);
        QDataStream ds(bytes);
        ds.setByteOrder(QDataStream::LittleEndian);
        ds.setFloatingPointPrecision(QDataStream::SinglePrecision);
        ds.skipRawData(80);
        quint32 triCount = 0;
        ds >> triCount;
        QCOMPARE(bytes.size(), qint64(84) + qint64(triCount) * 50);
        QVERIFY(triCount >= 2);

        ImuMembraneIFE::Settings settings;
        double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9, minZ = 1e9, maxZ = -1e9;
        for (quint32 t = 0; t < triCount; ++t) {
            float nx, ny, nz;
            ds >> nx >> ny >> nz;
            for (int v = 0; v < 3; ++v) {
                float x, y, z;
                ds >> x >> y >> z;
                QVERIFY(settings.containsXY(x, y));
                minX = std::min(minX, double(x));
                maxX = std::max(maxX, double(x));
                minY = std::min(minY, double(y));
                maxY = std::max(maxY, double(y));
                minZ = std::min(minZ, double(z));
                maxZ = std::max(maxZ, double(z));
            }
            quint16 attr = 0;
            ds >> attr;
        }
        QVERIFY(std::abs(minX - 0.0) < 1e-4);
        QVERIFY(std::abs(maxX - 1000.0) < 1e-4);
        QVERIFY(std::abs(minY - 0.0) < 1e-4);
        QVERIFY(std::abs(maxY - 1000.0) < 1e-4);
        QVERIFY(std::abs(minZ) < 1e-4 && std::abs(maxZ) < 1e-4);
        QVERIFY(!settings.containsXY(-1.0, 500.0));
        QVERIFY(!settings.containsXY(1001.0, 500.0));
    }

    void flatReferenceProducesZeroDisplacement() {
        for (auto type : {ImuMembraneIFE::SurfaceType::Lagrange, ImuMembraneIFE::SurfaceType::Q8}) {
            ImuMembraneIFE algo(type);
            const auto flat = makeFlatFrame();
            QVERIFY(algo.setReferenceFrame(flat));
            const auto dofs = algo.calculateFrameDofs(flat);
            QCOMPARE(int(dofs.size()), 54);
            for (double y : {0.0, 250.0, 500.0, 750.0, 1000.0}) {
                for (double x : {0.0, 250.0, 500.0, 750.0, 1000.0}) {
                    const auto d = algo.calculateDisplacement({x, y, 0.0}, dofs);
                    QVERIFY(std::abs(d[0]) < 1e-5);
                    QVERIFY(std::abs(d[1]) < 1e-5);
                    QVERIFY(std::abs(d[2]) < 1e-5);
                }
            }
            const auto bad = algo.calculateDisplacement({-10.0, 500.0, 0.0}, dofs);
            QVERIFY(!std::isfinite(bad[0]) && !std::isfinite(bad[1]) && !std::isfinite(bad[2]));
        }
    }

    void cylindricalBendMatchesAnalytical3D() {
        const double totalAngleDeg = 45.0;
        const double thetaTotal = totalAngleDeg * Pi / 180.0;
        const double Rmm = 1000.0 / thetaTotal;
        const auto flat = makeFlatFrame();
        const auto bent = makeCylindricalBendFrame(totalAngleDeg);

        for (auto type : {ImuMembraneIFE::SurfaceType::Lagrange, ImuMembraneIFE::SurfaceType::Q8}) {
            ImuMembraneIFE algo(type);
            QVERIFY(algo.setReferenceFrame(flat));
            QElapsedTimer timer;
            timer.start();
            const auto dofs = algo.calculateFrameDofs(bent);
            const qint64 elapsedMs = timer.elapsed();
            QCOMPARE(int(dofs.size()), 54);

            // Anchor P21 = (0,0,0) must have zero displacement.
            const auto anchor = algo.calculateDisplacement({0.0, 0.0, 0.0}, dofs);
            QVERIFY(std::abs(anchor[0]) < 1e-9);
            QVERIFY(std::abs(anchor[1]) < 1e-9);
            QVERIFY(std::abs(anchor[2]) < 1e-9);

            double sqErr = 0.0;
            int count = 0;
            for (double y : {0.0, 250.0, 500.0, 750.0, 1000.0}) {
                for (double x : {0.0, 250.0, 500.0, 750.0, 1000.0}) {
                    const auto d = algo.calculateDisplacement({x, y, 0.0}, dofs);
                    const double predX = x + d[0] * 1000.0;
                    const double predY = y + d[1] * 1000.0;
                    const double predZ = d[2] * 1000.0;
                    const double trueX = Rmm * std::sin(x / Rmm);
                    const double trueY = y;
                    const double trueZ = Rmm * (1.0 - std::cos(x / Rmm));
                    const double ex = predX - trueX;
                    const double ey = predY - trueY;
                    const double ez = predZ - trueZ;
                    sqErr += ex * ex + ey * ey + ez * ez;
                    ++count;
                }
            }
            const double rmseMm = std::sqrt(sqErr / count);
            qInfo() << algo.IFEId() << "45deg cylindrical bend 3D RMSE (mm):" << rmseMm
                    << "solve time (ms):" << elapsedMs;
            QVERIFY2(rmseMm < 15.0, qPrintable(QString("RMSE too large: %1 mm").arg(rmseMm)));
        }
    }

    void mountingOrderPermutationAligns() {
        const std::array<int, core::ImuCount> permuted{{0x57, 0x56, 0x55, 0x54,
                                                        0x53, 0x52, 0x51, 0x50}};
        ImuMembraneIFE a(ImuMembraneIFE::SurfaceType::Q8);
        QVERIFY(a.setReferenceFrame(makeFlatFrame()));
        const auto dofsA = a.calculateFrameDofs(makeCylindricalBendFrame(35.0));

        ImuMembraneIFE::Settings sB;
        sB.surfaceType = ImuMembraneIFE::SurfaceType::Q8;
        sB.sensorAddresses = permuted;
        ImuMembraneIFE b(sB);
        QVERIFY(b.setReferenceFrame(makeFlatFrame(permuted)));
        const auto dofsB = b.calculateFrameDofs(makeCylindricalBendFrame(35.0, permuted));

        QCOMPARE(dofsA.size(), dofsB.size());
        for (size_t i = 0; i < dofsA.size(); ++i)
            QVERIFY(std::abs(dofsA[i] - dofsB[i]) < 1e-6);
    }

    void calculationControlDispatchesDisplacementsForBothMethods() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        qputenv("FOSD_CONFIG_FILE", (tempDir.path() + "/runtime.ini").toUtf8());

        CalculationControl control;
        const auto model = core::MeshGeometry::fromPoints({
            {0, {0.0, 0.0, 0.0}}, {1, {500.0, 500.0, 0.0}}, {2, {1000.0, 1000.0, 0.0}}});

        QSignalSpy modelSpy(&control, &CalculationControl::modelAccepted);
        control.setModel(model);
        QTRY_VERIFY(modelSpy.count() >= 1);

        for (auto method : {ReconstructionMethod::ImuLagrange1m, ReconstructionMethod::ImuQ81m}) {
            control.selectReconstructionMethod(method);
            QSignalSpy cfgSpy(&control, &CalculationControl::configurationAccepted);
            auto refSnap = std::make_shared<core::FrameSnapshot>();
            refSnap->revision = 1;
            refSnap->data = std::make_shared<core::ImuFrame>(makeFlatFrame());
            control.setImuReference(refSnap);
            QTRY_VERIFY(cfgSpy.count() >= 1);

            QSignalSpy resSpy(&control, &CalculationControl::resultReady);
            auto bendSnap = std::make_shared<core::FrameSnapshot>();
            bendSnap->revision = 2;
            bendSnap->data = std::make_shared<core::ImuFrame>(makeCylindricalBendFrame(30.0));
            control.submitFrame(bendSnap);
            QTRY_VERIFY(resSpy.count() >= 1);

            const auto result = resSpy.last().at(0).value<core::CalculationResultPtr>();
            QVERIFY(result != nullptr);
            QVERIFY(result->meshGeometry && result->meshGeometry->pointIds == model.pointIds);
            QVERIFY(core::DeformationResultAccessor::hasFullDisplacements(*result, model.vertexCount()));
            // P21 anchor displacement is zero; far corner contracts in X and rises in Z.
            std::array<double, 3> anchor{}, corner{};
            QVERIFY(core::DeformationResultAccessor::displacementById(*result, 0, anchor));
            QVERIFY(core::DeformationResultAccessor::displacementById(*result, 2, corner));
            QVERIFY(std::abs(anchor[2]) < 1e-6);
            QVERIFY(corner[0] < -10.0);
            QVERIFY(corner[2] > 50.0);
        }
        qunsetenv("FOSD_CONFIG_FILE");
    }
};

QTEST_MAIN(ImuMembraneTests)
#include "imu_membrane_tests.moc"
