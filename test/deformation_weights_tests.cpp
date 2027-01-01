#include "ParameterTestIsolation.h"
#include "calculation/CalculationControl.h"
#include "calculation/fbg/HYYIFE.h"
#include "calculation/fbg/Wing3FbgIFE.h"
#include "calculation/fbg/YzxFiveIFE.h"
#include "calculation/imu/ImuBSplineIFE.h"
#include "calculation/imu/ImuMembraneIFE.h"
#include "core/models/DeformationResultAccessor.h"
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

core::MeshGeometry model(std::initializer_list<std::array<double, 3>> points) {
    core::MeshGeometry mesh;
    for (const auto &point : points) {
        mesh.pointIds.push_back(7 + 35 * mesh.pointIds.size());
        mesh.positionsMm.push_back(point);
    }
    if (!mesh.finalizeInPlace())
        return {};
    return mesh;
}

void compareStatistics(const core::DeformationStatistics &reduced,
                       const core::DeformationStatistics &full) {
    QVERIFY(reduced.valid && full.valid);
    QCOMPARE(reduced.precision, core::StatPrecision::Double);
    QCOMPARE(full.precision, core::StatPrecision::Double);
    QCOMPARE(reduced.modelRevision, full.modelRevision);
    QCOMPARE(reduced.configurationRevision, full.configurationRevision);
    for (int axis = 0; axis < 3; ++axis) {
        QVERIFY(std::abs(reduced.minMm[axis] - full.minMm[axis]) <= 1e-12);
        QVERIFY(std::abs(reduced.maxMm[axis] - full.maxMm[axis]) <= 1e-12);
        QVERIFY(std::abs(reduced.maxAbsMm[axis] - full.maxAbsMm[axis]) <= 1e-12);
    }
    QVERIFY(std::abs(reduced.minMagnitudeMm - full.minMagnitudeMm) <= 1e-12);
    QVERIFY(std::abs(reduced.maxMagnitudeMm - full.maxMagnitudeMm) <= 1e-12);
}

void checkCompiled(const QString &name, const IFrameIFE &algorithm,
                   const core::MeshGeometry &mesh, const NodeDofs &dofs) {
    const auto compiled = algorithm.compileModelWeights(mesh, 1, 2);
    QVERIFY2(compiled, qPrintable(name + QStringLiteral(" did not compile")));
    const auto packed = compiled->packGpuWeights();
    const auto offsets = compiled->packGpuConstOffsets();
    std::vector<double> flat;
    core::DeformationStatistics full, reduced;
    QVERIFY(compiled->evaluateAllMm(dofs.data(), dofs.size(), flat, true, &full));
    QCOMPARE(flat.size(), mesh.vertexCount() * 3);
    QVERIFY(compiled->reduceStatisticsMm(dofs.data(), dofs.size(), reduced));
    compareStatistics(reduced, full);

    double maxDouble = 0.0, maxFloat = 0.0;
    for (qsizetype i = 0; i < mesh.pointIds.size(); ++i) {
        const auto &p = mesh.positionsMm[i];
        const auto expected = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
        Displacement actual{};
        QVERIFY(compiled->evaluatePointByIdMm(mesh.pointIds[i], dofs.data(), dofs.size(), actual));
        const auto span = compiled->spans[size_t(i)];
        const size_t base = 3 * size_t(i);
        std::array<float, 3> simulated{offsets[base], offsets[base + 1], offsets[base + 2]};
        for (uint32_t j = span.offset; j < span.offset + span.count; ++j) {
            const auto &weight = packed[j];
            const float dof = float(dofs[size_t(weight.dofIndex)]);
            simulated[0] += weight.wx * dof;
            simulated[1] += weight.wy * dof;
            simulated[2] += weight.wz * dof;
        }
        for (int axis = 0; axis < 3; ++axis) {
            const double target = expected[axis] * 1000.0;
            QVERIFY(std::isfinite(target) && std::isfinite(simulated[axis]));
            QVERIFY(std::isfinite(actual[axis]) && std::isfinite(flat[base + axis]));
            maxDouble = std::max({maxDouble, std::abs(actual[axis] - target),
                                  std::abs(flat[base + axis] - target)});
            maxFloat = std::max(maxFloat, std::abs(double(simulated[axis]) - target));
        }
    }
    qInfo() << name << "maxDoubleMm" << maxDouble << "maxFloatMm" << maxFloat;
    QVERIFY2(maxDouble <= 1e-11, qPrintable(name + QStringLiteral(" CPU error exceeded bound")));
    QVERIFY2(maxFloat <= 1e-3, qPrintable(name + QStringLiteral(" float error exceeded bound")));
}

} // namespace

class DeformationWeightsTests final : public QObject {
    Q_OBJECT
    ParameterTestIsolation m_parameterIsolation;
private slots:
    void init() {
        m_parameterIsolation.reset();
    }

    void allAlgorithmsPrecision() {
        {
            HYYIFE algorithm;
            const auto points = model({{0., 10., 0.}, {350., 17., -4.}, {1400., 0., 0.}});
            const auto dofs = algorithm.calculateDofs(Strain(12, 1e-4));
            checkCompiled(QStringLiteral("HYYIFE"), algorithm, points, dofs);
        }
        {
            Wing3FbgIFE algorithm;
            const auto points = model({{0., 10., 0.}, {800., 17., -4.}, {1600., 0., 0.},
                                       {1601., 0., 0.}});
            const auto dofs = algorithm.calculateDofs({1e-4, 1.1e-4, 0.9e-4});
            checkCompiled(QStringLiteral("Wing3FbgIFE"), algorithm, points, dofs);
        }
        {
            YzxFiveIFE algorithm(syntheticYzxGeometry());
            QVERIFY(algorithm.isValid());
            const auto points = model({{0., 0., 0.}, {450., 0., 0.}, {900., 0., 0.},
                                       {450., -760., 0.}});
            const auto dofs = algorithm.calculateDofs(Strain(30, 1e-4));
            QVERIFY(!dofs.empty());
            checkCompiled(QStringLiteral("YzxFiveIFE"), algorithm, points, dofs);
        }
        {
            ImuBSplineIFE algorithm;
            const auto points = model({{50., 110., 0.}, {450., 310., 17.}, {850., 510., -4.}});
            std::vector<double> dofs(12);
            for (size_t i = 0; i < dofs.size(); ++i) dofs[i] = 0.01 * double(i + 1);
            checkCompiled(QStringLiteral("ImuBSplineIFE"), algorithm, points, dofs);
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
            checkCompiled(name, algorithm, points, dofs);
            QVERIFY(!algorithm.compileModelWeights(model({{1001., 500., 0.}}), 1, 1));
        }
    }

    void reorderedMeshKeepsDisplacementsAlignedById() {
        const auto first = core::MeshGeometry::fromPoints(
            {{7, {0., 0., 0.}}, {42, {700., 0., 0.}}, {93, {1400., 0., 0.}}});
        const auto reordered = core::MeshGeometry::fromPoints(
            {{93, {1400., 0., 0.}}, {7, {0., 0., 0.}}, {42, {700., 0., 0.}}});
        QCOMPARE(first.vertexCount(), reordered.vertexCount());
        QVERIFY(first.pointIds != reordered.pointIds);
        CalculationControl control;
        QSignalSpy results(&control, &CalculationControl::resultReady);
        control.setConfiguration(validConfiguration());
        QVector<double> dofs(20, 0.);
        dofs[0] = 0.001;
        dofs[8] = 0.002;
        dofs[16] = 0.003;
        control.setModel(first);
        control.submitReplayDofs(sourceFrame(1), QStringLiteral("HYY.IFE"), dofs);
        QTRY_COMPARE(results.count(), 1);
        const auto a = control.dataModel()->latest();
        control.setModel(reordered);
        control.submitReplayDofs(sourceFrame(2), QStringLiteral("HYY.IFE"), dofs);
        QTRY_COMPARE(results.count(), 2);
        const auto b = control.dataModel()->latest();
        QVERIFY(a && b && a->compiledModel && b->compiledModel);
        QVERIFY(a->meshGeometry && a->meshGeometry->pointIds == first.pointIds);
        QVERIFY(b->meshGeometry && b->meshGeometry->pointIds == reordered.pointIds);
        QVERIFY(b->modelRevision > a->modelRevision);
        QVERIFY(!b->compiledModel->sortedPointIds && !b->compiledModel->contiguousPointIds);
        QVERIFY(a->flatDisplacementsMm != b->flatDisplacementsMm);
        for (qsizetype i = 0; i < first.pointIds.size(); ++i) {
            Displacement original{}, moved{};
            const auto id = first.pointIds[i];
            QVERIFY(core::DeformationResultAccessor::displacementById(*a, id, original));
            QVERIFY(core::DeformationResultAccessor::displacementById(*b, id, moved));
            QCOMPARE(original[0], double(i + 1));
            QVERIFY(moved == original);
        }
    }

    void accessorRejectsTruncatedAndMissingIds() {
        using Accessor = core::DeformationResultAccessor;
        constexpr core::PointId high = core::PointId(1) << 32;
        constexpr core::PointId maxId = std::numeric_limits<core::PointId>::max();
        const auto contiguous = core::MeshGeometry::fromPoints(
            {{0, {0., 0., 0.}}, {1, {700., 0., 0.}}, {2, {1400., 0., 0.}}});
        const auto sparse = core::MeshGeometry::fromPoints(
            {{maxId, {0., 0., 0.}}, {7, {700., 0., 0.}}, {high, {1400., 0., 0.}}});
        HYYIFE algorithm;
        core::CalculationResult result;
        result.nodeDofs = QVector<double>(20, 0.);
        result.nodeDofs[0] = 0.001;
        result.nodeDofs[8] = 0.002;
        result.nodeDofs[16] = 0.003;
        const auto denseWeights = algorithm.compileModelWeights(contiguous, 1, 1);
        const auto sparseWeights = algorithm.compileModelWeights(sparse, 2, 1);
        QVERIFY(denseWeights && denseWeights->contiguousPointIds);
        QVERIFY(sparseWeights && !sparseWeights->contiguousPointIds && !sparseWeights->sortedPointIds);
        Displacement delta{};
        for (bool deferred : {false, true}) {
            result.gpuDeferredPoints = deferred;
            result.flatDisplacementsMm.clear();
            if (!deferred)
                QVERIFY(denseWeights->evaluateAllMm(result.nodeDofs.constData(), result.nodeDofs.size(),
                                                    result.flatDisplacementsMm));
            result.compiledModel = denseWeights;
            result.meshGeometry.reset();
            QVERIFY(Accessor::displacementById(result, 0, delta));
            QCOMPARE(delta[0], 1.0);
            QVERIFY(!Accessor::displacementById(result, high, delta));
            QVERIFY(!Accessor::displacementById(result, maxId, delta));
            QVERIFY(!Accessor::displacementById(result, -1, delta));

            // Same coordinate rows, different sparse IDs. No geometry is available for lookup.
            result.compiledModel = sparseWeights;
            for (qsizetype i = 0; i < sparse.pointIds.size(); ++i) {
                QVERIFY(Accessor::displacementById(result, sparse.pointIds[i], delta));
                QCOMPARE(delta[0], double(i + 1));
            }
            QVERIFY(!Accessor::displacementById(result, 0, delta));
            QVERIFY(!Accessor::displacementById(result, high + 1, delta));

            result.meshGeometry = std::make_shared<const core::MeshGeometry>(sparse);
            QVERIFY(Accessor::displacementById(result, maxId, delta));
            QCOMPARE(delta[0], 1.0);
            QVERIFY(Accessor::displacementById(result, high, delta));
            QCOMPARE(delta[0], 3.0);

            // A supplied geometry is authoritative, even if compiled weights contain that ID.
            result.meshGeometry = std::make_shared<const core::MeshGeometry>(contiguous);
            QVERIFY2(!Accessor::displacementById(result, high, delta),
                     deferred ? "Deferred weights bypassed mesh IDs" : "Flat lookup bypassed mesh IDs");
            QVERIFY(!Accessor::displacementById(result, maxId, delta));
            QVERIFY(!Accessor::displacementById(result, 7, delta));
        }
    }

    void extremaHandleLargeFiniteNumbersAndRejectNaN() {
        core::detail::DisplacementExtrema extrema;
        const Displacement huge{3e200, -4e200, 12e200};
        const Displacement invalid{0., std::numeric_limits<double>::quiet_NaN(), 0.};
        QVERIFY(extrema.add(huge.data()));
        QVERIFY(!extrema.add(invalid.data()));
        core::DeformationStatistics stats;
        QVERIFY(extrema.finish(stats, 1, 2));
        const double magnitude = std::hypot(huge[0], huge[1], huge[2]);
        QVERIFY(std::isfinite(stats.maxMagnitudeMm) && stats.maxMagnitudeMm > 1e154);
        QCOMPARE(stats.minMagnitudeMm, magnitude);
        QCOMPARE(stats.maxMagnitudeMm, magnitude);
        QVERIFY(stats.minMm == huge && stats.maxMm == huge);
    }

    void calculationControlGpuDeferredAndDirtyFrames() {
        CalculationControl control;
        QSignalSpy results(&control, &CalculationControl::resultReady);
        QSignalSpy errors(&control, &CalculationControl::errorOccurred);
        control.setConfiguration(validConfiguration());
        const auto mesh = model({{0., 0., 0.}, {350., 17., -4.}});
        control.setModel(mesh);
        control.setExternalPoints({{99, {200., 0., 0.}}});
        const QString id = QStringLiteral("HYY.IFE");
        const QVector<double> dofs(20, 1e-3);
        QVector<double> dirty = dofs;
        dirty.last() = std::numeric_limits<double>::quiet_NaN();
        control.setGpuDeformationEnabled(true);
        control.submitReplayDofs(sourceFrame(1), id, dofs);
        QTRY_COMPARE(results.size(), 1);
        const auto gpu = control.dataModel()->latest();
        QVERIFY(gpu && gpu->gpuDeferredPoints && gpu->compiledModel && gpu->meshGeometry);
        QVERIFY(gpu->flatDisplacementsMm.empty() && !gpu->statistics);
        QCOMPARE(gpu->nodeDofs, dofs);
        QVERIFY(gpu->externalDisplacementsMm.contains(99));
        control.submitReplayDofs(sourceFrame(2), id, dirty);
        control.submitReplayDofs(sourceFrame(3), id, QVector<double>(19, 1e-3));
        QTRY_COMPARE(errors.size(), 2);
        QCOMPARE(results.size(), 1);
        QCOMPARE(control.dataModel()->latest(), gpu);

        control.setGpuDeformationEnabled(false);
        control.submitReplayDofs(sourceFrame(4), id, dofs);
        QTRY_COMPARE(results.size(), 2);
        const auto cpu = control.dataModel()->latest();
        QVERIFY(cpu && !cpu->gpuDeferredPoints && cpu->compiledModel && cpu->meshGeometry);
        QVERIFY(core::DeformationResultAccessor::hasFullDisplacements(*cpu, mesh.vertexCount()));
        QVERIFY(cpu->statistics && cpu->statistics->matchesResult(
            cpu->modelRevision, cpu->configurationRevision, cpu->revision, core::StatPrecision::Double));
        QVERIFY(cpu->externalDisplacementsMm == gpu->externalDisplacementsMm);
        for (const auto pointId : mesh.pointIds) {
            Displacement expected{}, actual{};
            QVERIFY(core::DeformationResultAccessor::displacementById(*cpu, pointId, expected));
            QVERIFY(core::DeformationResultAccessor::displacementById(*gpu, pointId, actual));
            for (int axis = 0; axis < 3; ++axis)
                QVERIFY(std::abs(actual[axis] - expected[axis]) <= 1e-11);
        }
        control.submitReplayDofs(sourceFrame(5), id, dirty);
        control.submitReplayDofs(sourceFrame(6), id, QVector<double>(19, 1e-3));
        QTRY_COMPARE(errors.size(), 4);
        QCOMPARE(results.size(), 2);
        QCOMPARE(control.dataModel()->latest(), cpu);
    }

    void benchmarkDirectAndCompiledFlat() {
        HYYIFE algorithm;
        const NodeDofs dofs = algorithm.calculateDofs(Strain(12, 1e-4));
        for (int count : {10000, 100000}) {
            core::MeshGeometry points;
            points.pointIds.reserve(count);
            points.positionsMm.reserve(count);
            for (int i = 0; i < count; ++i) {
                points.pointIds.push_back(i);
                points.positionsMm.push_back({double(i % 1401), double(i % 37), 0.});
            }
            QVERIFY(points.finalizeInPlace());
            QElapsedTimer timer;
            timer.start();
            double directChecksum = 0.;
            for (const auto &p : points.positionsMm) {
                const auto d = algorithm.calculateDisplacement({p[0], p[1], p[2]}, dofs);
                directChecksum += d[0] + d[1] + d[2];
            }
            const qint64 directMs = timer.elapsed();
            timer.restart();
            const auto compiled = algorithm.compileModelWeights(points, 1, 1);
            const qint64 compileMs = timer.elapsed();
            QVERIFY(compiled);
            std::vector<double> flat;
            core::DeformationStatistics full, reduced;
            timer.restart();
            QVERIFY(compiled->evaluateAllMm(dofs.data(), dofs.size(), flat, true, &full));
            const qint64 flatMs = timer.elapsed();
            QVERIFY(compiled->reduceStatisticsMm(dofs.data(), dofs.size(), reduced, false));
            compareStatistics(reduced, full);
            QVERIFY(std::isfinite(directChecksum));
            qInfo() << "benchmark" << count << "direct_ms" << directMs
                    << "compile_ms" << compileMs << "flat_parallel_ms" << flatMs;
        }
    }

    void meshGeometryQVectorAndStatistics() {
        static_assert(std::is_same_v<decltype(core::MeshGeometry::pointIds), QVector<core::PointId>>);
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
