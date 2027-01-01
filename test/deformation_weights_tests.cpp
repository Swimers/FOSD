#include "ParameterTestIsolation.h"
#include "calculation/CalculationControl.h"
#include "calculation/fbg/HYYIFE.h"
#include "calculation/fbg/Wing3FbgIFE.h"
#include "calculation/fbg/YzxFiveIFE.h"
#include "calculation/imu/ImuBSplineIFE.h"
#include "calculation/imu/ImuMembraneIFE.h"
#include "core/models/DeformationStatistics.h"
#include "core/models/MeshGeometry.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <type_traits>
#include <vector>

using namespace fosd;
using namespace fosd::Calculation;

namespace {

CalculationConfiguration validConfiguration() {
    CalculationConfiguration configuration;
    configuration.strainCalibration.originalWavelength.assign(12, 1000.0);
    configuration.strainCalibration.calibrationFactor = 1.0;
    configuration.strainCalibration.A = 1.0;
    for (int index = 0; index < 12; ++index) {
        configuration.channelCalibration.channelIndices.push_back(index);
        configuration.channelCalibration.calibrationFactors.push_back(1.0);
    }
    return configuration;
}

core::FrameSnapshotPtr sourceFrame(quint64 revision = 1) {
    core::FrameSnapshot snapshot;
    snapshot.protocolId = QStringLiteral("synthetic");
    snapshot.revision = revision;
    return std::make_shared<const core::FrameSnapshot>(std::move(snapshot));
}

QJsonObject syntheticYzxGeometry() {
    const QByteArray json = R"json({
      "beta":[0,0,0,0,0,45],
      "sensorPos":[
       [[261.2,-10,0],[376.5,10,0],[414.15,-2.5882,9.6593],[442.39,-10,0],[517.69,8.6603,5],[644.75,-7.0711,-7.0711]],
       [[136.48,-8.6603,5],[334.14,-10,0],[512.98,8.6603,-5],[569.45,-8.6603,5],[637.69,-10,0],[680.05,5,-8.6603]],
       [[185.9,-8.6603,-5],[409.44,8.6603,-5],[418.85,2.5882,-9.6593],[463.56,8.6603,5],[625.93,5,8.6603],[661.23,5,8.6603]],
       [[207.07,-5,8.6603],[343.55,2.5882,-9.6593],[416.5,-10,0],[475.33,-2.5882,9.6593],[541.22,-8.6603,-5],[635.34,-7.0711,7.0711]],
       [[651.81,5,8.6603],[578.87,8.6603,-5],[508.27,-2.5882,9.6593],[477.68,0,-10],[390.62,-10,0],[385.91,8.6603,5]]],
      "sectionX":[[240,300,400,340,460,320],[240,300,340,460,500,800],[240,300,340,460,500,800],[240,300,340,460,500,800],[366,450,369,487,413,786]]
    })json";
    return QJsonDocument::fromJson(json).object();
}

core::ModelData model(std::initializer_list<std::array<double, 3>> points) {
    core::ModelData output;
    core::PointId id = 7;
    for (const auto &point : points) {
        output.insert(id, QVector<double>{point[0], point[1], point[2]});
        id += 35;
    }
    return output;
}

using Expected = std::function<std::array<double, 3>(const std::array<double, 3> &)>;

void checkCompiled(const QString &name, const core::CompiledDeformationModelPtr &compiled,
                   const core::ModelData &points, const std::vector<double> &dofs,
                   const Expected &expected, double &maxDouble, double &maxFloat) {
    QVERIFY2(compiled, qPrintable(name + QStringLiteral(" did not compile")));
    const auto packed = compiled->packGpuWeights();
    const auto offsets = compiled->packGpuConstOffsets();
    maxDouble = maxFloat = 0.0;
    size_t index = 0;
    for (auto point = points.cbegin(); point != points.cend(); ++point, ++index) {
        std::array<double, 3> actual{};
        QVERIFY(compiled->evaluatePointByIdMm(point.key(), dofs.data(), dofs.size(), actual));
        const auto target = expected({point.value()[0], point.value()[1], point.value()[2]});
        for (int axis = 0; axis < 3; ++axis)
            maxDouble = std::max(maxDouble, std::abs(actual[axis] - target[axis]));

        const auto span = compiled->spans[index];
        std::array<float, 3> simulated{{offsets[index * 3], offsets[index * 3 + 1],
                                        offsets[index * 3 + 2]}};
        for (uint32_t i = span.offset; i < span.offset + span.count; ++i) {
            const auto &weight = packed[i];
            const float dof = float(dofs[size_t(weight.dofIndex)]);
            simulated[0] += weight.wx * dof;
            simulated[1] += weight.wy * dof;
            simulated[2] += weight.wz * dof;
        }
        for (int axis = 0; axis < 3; ++axis)
            maxFloat = std::max(maxFloat, std::abs(double(simulated[axis]) - target[axis]));
    }
    QVERIFY2(maxDouble <= 1e-11, qPrintable(name + QStringLiteral(" CPU error exceeded bound")));
    QVERIFY2(maxFloat <= 1e-3, qPrintable(name + QStringLiteral(" float error exceeded bound")));
}

} // namespace

class DeformationWeightsTests final : public QObject {
    Q_OBJECT
    ParameterTestIsolation m_parameterIsolation;
private slots:
    void allAlgorithmsPrecision() {
        double maxDouble = 0.0, maxFloat = 0.0;
        {
            HYYIFE algorithm;
            const auto points = model({{0., 10., 0.}, {350., 17., -4.}, {1400., 0., 0.}});
            const auto dofs = algorithm.calculateDofs(Strain(12, 1e-4));
            checkCompiled(QStringLiteral("HYYIFE"), algorithm.compileModelWeights(points, 1, 1),
                          points, dofs, [&](const auto &p) {
                              const auto d = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
                              return std::array<double, 3>{{d[0] * 1000., d[1] * 1000., d[2] * 1000.}};
                          }, maxDouble, maxFloat);
            qInfo() << "HYYIFE maxDoubleMm" << maxDouble << "maxFloatMm" << maxFloat;
        }
        {
            Wing3FbgIFE algorithm;
            const auto points = model({{0., 10., 0.}, {800., 17., -4.}, {1600., 0., 0.},
                                       {1601., 0., 0.}});
            const auto dofs = algorithm.calculateDofs({1e-4, 1.1e-4, 0.9e-4});
            checkCompiled(QStringLiteral("Wing3FbgIFE"), algorithm.compileModelWeights(points, 1, 1),
                          points, dofs, [&](const auto &p) {
                              const auto d = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
                              return std::array<double, 3>{{d[0] * 1000., d[1] * 1000., d[2] * 1000.}};
                          }, maxDouble, maxFloat);
            qInfo() << "Wing3FbgIFE maxDoubleMm" << maxDouble << "maxFloatMm" << maxFloat;
        }
        {
            YzxFiveIFE algorithm(syntheticYzxGeometry());
            QVERIFY(algorithm.isValid());
            const auto points = model({{0., 0., 0.}, {450., 0., 0.}, {900., 0., 0.},
                                       {450., -760., 0.}});
            const auto dofs = algorithm.calculateDofs(Strain(30, 1e-4));
            QVERIFY(!dofs.empty());
            checkCompiled(QStringLiteral("YzxFiveIFE"), algorithm.compileModelWeights(points, 1, 1),
                          points, dofs, [&](const auto &p) {
                              const auto d = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
                              return std::array<double, 3>{{d[0] * 1000., d[1] * 1000., d[2] * 1000.}};
                          }, maxDouble, maxFloat);
            qInfo() << "YzxFiveIFE maxDoubleMm" << maxDouble << "maxFloatMm" << maxFloat;
        }
        {
            ImuBSplineIFE algorithm;
            const auto points = model({{50., 110., 0.}, {450., 310., 17.}, {850., 510., -4.}});
            std::vector<double> dofs(12);
            for (size_t i = 0; i < dofs.size(); ++i) dofs[i] = 0.01 * double(i + 1);
            checkCompiled(QStringLiteral("ImuBSplineIFE"), algorithm.compileModelWeights(points, 1, 1),
                          points, dofs, [&](const auto &p) {
                              const auto d = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
                              return std::array<double, 3>{{d[0] * 1000., d[1] * 1000., d[2] * 1000.}};
                          }, maxDouble, maxFloat);
            qInfo() << "ImuBSplineIFE maxDoubleMm" << maxDouble << "maxFloatMm" << maxFloat;
            QVERIFY(!algorithm.compileModelWeights(model({{851., 310., 0.}}), 1, 1));
        }
        for (ImuMembraneIFE::SurfaceType type : {ImuMembraneIFE::SurfaceType::Lagrange,
                                                   ImuMembraneIFE::SurfaceType::Q8}) {
            ImuMembraneIFE algorithm(type);
            const auto points = model({{0., 0., 0.}, {500., 500., 17.}, {1000., 1000., -4.}});
            std::vector<double> dofs(54);
            for (size_t i = 0; i < dofs.size(); ++i) dofs[i] = 0.001 * double(i + 1);
            const QString name = type == ImuMembraneIFE::SurfaceType::Lagrange
                ? QStringLiteral("ImuLagrange1m") : QStringLiteral("ImuQ81m");
            checkCompiled(name, algorithm.compileModelWeights(points, 1, 1), points, dofs,
                          [&](const auto &p) {
                              const auto d = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
                              return std::array<double, 3>{{d[0] * 1000., d[1] * 1000., d[2] * 1000.}};
                          }, maxDouble, maxFloat);
            qInfo() << name << "maxDoubleMm" << maxDouble << "maxFloatMm" << maxFloat;
            QVERIFY(!algorithm.compileModelWeights(model({{1001., 500., 0.}}), 1, 1));
        }
    }

    void calculationControlGpuDeferredAndDirtyFrames() {
        CalculationControl control;
        QSignalSpy results(&control, &CalculationControl::resultReady);
        QSignalSpy errors(&control, &CalculationControl::errorOccurred);
        control.setConfiguration(validConfiguration());
        core::ModelData mesh;
        mesh.insert(7, {0., 0., 0.});
        mesh.insert(42, {350., 17., -4.});
        control.setModel(mesh);
        control.setExternalPoints({{99, {200., 0., 0.}}});
        control.setGpuDeformationEnabled(true);
        QTRY_VERIFY_WITH_TIMEOUT(control.dataModel()->latest() == nullptr, 1000);
        auto source = sourceFrame(1);
        control.submitReplayDofs(source, QStringLiteral("HYY.IFE"), QVector<double>(20, 1e-3));
        QTRY_COMPARE(results.size(), 1);
        auto first = control.dataModel()->latest();
        QVERIFY(first->gpuDeferredPoints);
        QVERIFY(first->compiledModel);
        QVERIFY(first->displacementMap.isEmpty());
        QCOMPARE(first->nodeDofs.size(), 20);
        QVERIFY(first->externalDeformedModel.contains(99));
        control.submitReplayDofs(sourceFrame(2), QStringLiteral("HYY.IFE"),
                                 QVector<double>(20, std::numeric_limits<double>::quiet_NaN()));
        QTRY_COMPARE(errors.size(), 1);
        QCOMPARE(control.dataModel()->latest(), first);
    }

    void benchmarkOldQMapAndCompiledFlat() {
        HYYIFE algorithm;
        const NodeDofs dofs = algorithm.calculateDofs(Strain(12, 1e-4));
        for (int count : {10000, 100000}) {
            core::ModelData points;
            for (int i = 0; i < count; ++i)
                points.insert(i, {double(i % 1401), double(i % 37), 0.});
            QElapsedTimer timer;
            timer.start();
            double oldChecksum = 0.;
            for (auto point = points.cbegin(); point != points.cend(); ++point) {
                const auto d = algorithm.calculateDisplacement(
                    {point.value()[0], point.value()[1], point.value()[2]}, dofs);
                oldChecksum += d[0] + d[1] + d[2];
            }
            const qint64 oldMs = timer.elapsed();
            timer.restart();
            const auto compiled = algorithm.compileModelWeights(points, 1, 1);
            const qint64 compileMs = timer.elapsed();
            std::vector<double> flat;
            timer.restart();
            QVERIFY(compiled->evaluateAllMm(dofs.data(), dofs.size(), flat));
            const qint64 flatMs = timer.elapsed();
            QVERIFY(std::isfinite(oldChecksum));
            qInfo() << "benchmark" << count << "old_qmap_ms" << oldMs
                    << "compile_ms" << compileMs << "flat_parallel_ms" << flatMs;
        }
    }

    void meshGeometryQVectorAndStatistics() {
        static_assert(std::is_same_v<decltype(core::MeshGeometry::positionsMm),
                                     QVector<std::array<double, 3>>>,
                      "MeshGeometry::positionsMm must strictly be QVector<std::array<double, 3>>");

        const auto contiguous = core::MeshGeometry::fromPoints(
            {{0, {1.0, 2.0, 3.0}}, {1, {4.0, 5.0, 6.0}}, {2, {7.0, 8.0, 9.0}}});
        QVERIFY(contiguous.isValid() && contiguous.contiguousZeroBased);
        QVERIFY(contiguous.idToIndex.empty());
        uint32_t idx = 99;
        QVERIFY(contiguous.indexOf(2, idx));
        QCOMPARE(idx, 2u);
        QVERIFY(!contiguous.indexOf(3, idx));
        QVERIFY(!contiguous.indexOf(-1, idx));
        QVERIFY(!contiguous.indexOf(std::numeric_limits<core::PointId>::max(), idx));
        QVERIFY(!contiguous.indexOf(core::PointId(1ULL << 32), idx));
        std::array<double, 3> pos{};
        QVERIFY(contiguous.positionById(1, pos));
        QCOMPARE(pos[0], 4.0);
        QCOMPARE(pos[2], 6.0);

        const auto sparse = core::MeshGeometry::fromPoints(
            {{10, {1.0, 0.0, 0.0}}, {std::numeric_limits<core::PointId>::max(), {2.0, 0.0, 0.0}},
             {5, {3.0, 0.0, 0.0}}});
        QVERIFY(sparse.isValid() && !sparse.contiguousZeroBased);
        QCOMPARE(sparse.idToIndex.size(), size_t(3));
        QVERIFY(sparse.indexOf(std::numeric_limits<core::PointId>::max(), idx));
        QCOMPARE(idx, 1u);
        QVERIFY(sparse.indexOf(5, idx));
        QCOMPARE(idx, 2u);
        QVERIFY(!sparse.indexOf(6, idx));

        core::MeshGeometry bad;
        QVERIFY(!bad.finalize({0, 0}, {{0, 0, 0}, {1, 0, 0}}));
        QVERIFY(!bad.finalize({-1}, {{0, 0, 0}}));
        QVERIFY(!bad.finalize({0, 1}, {{0, 0, 0}}));
        QVERIFY(!bad.finalize({0}, {{std::numeric_limits<double>::quiet_NaN(), 0, 0}}));

        core::DeformationStatisticsCache cache;
        auto sFloat = std::make_shared<core::DeformationStatistics>();
        sFloat->valid = true;
        sFloat->modelRevision = 1;
        sFloat->configurationRevision = 2;
        sFloat->resultRevision = 5;
        sFloat->precision = core::StatPrecision::Float;
        sFloat->minMm = {{-2.0, 1.0, 0.0}};
        sFloat->maxMm = {{3.0, 4.0, 0.0}};
        sFloat->maxAbsMm = {{3.0, 4.0, 0.0}};
        sFloat->minMagnitudeMm = 1.0;
        sFloat->maxMagnitudeMm = 5.0;
        cache.store(sFloat);
        QVERIFY(cache.find(1, 2, 5, core::StatPrecision::Float) != nullptr);
        QVERIFY(cache.find(1, 2, 5, core::StatPrecision::Double) == nullptr);
        double lo = 0, hi = 0;
        QVERIFY(sFloat->rangeForField(0, true, lo, hi));
        QCOMPARE(lo, 0.0);
        QCOMPARE(hi, 3.0);
        QVERIFY(sFloat->rangeForField(1, true, lo, hi));
        QCOMPARE(lo, 1.0);
        QCOMPARE(hi, 4.0);

        auto sDouble = std::make_shared<core::DeformationStatistics>(*sFloat);
        sDouble->precision = core::StatPrecision::Double;
        cache.store(sDouble);
        QVERIFY(cache.find(1, 2, 5, core::StatPrecision::Double) != nullptr);
        // Reject stale result, config, and model revisions.
        auto sStale = std::make_shared<core::DeformationStatistics>(*sDouble);
        sStale->resultRevision = 4;
        cache.store(sStale);
        QCOMPARE(cache.latest()->resultRevision, quint64(5));
        sStale->configurationRevision = 1;
        sStale->resultRevision = 99;
        cache.store(sStale);
        QCOMPARE(cache.latest()->configurationRevision, quint64(2));
        sStale->modelRevision = 0;
        sStale->configurationRevision = 99;
        cache.store(sStale);
        QCOMPARE(cache.latest()->modelRevision, quint64(1));
    }
};

QTEST_MAIN(DeformationWeightsTests)
#include "deformation_weights_tests.moc"
