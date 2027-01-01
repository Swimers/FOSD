#include "ParameterTestIsolation.h"
#include "calculation/CalculationControl.h"
#include "core/models/DeformationResultAccessor.h"
#include "replay/ReplayControl.h"
#include "replay/engine/ReplayClock.h"
#include "replay/readers/CsvReplayReader.h"
#include "replay/readers/ImuReplayReader.h"
#include "replay/readers/ReplayReaderFactory.h"
#include "replay/readers/SqliteReplayReader.h"
#include "storage/ImuStorageControl.h"
#include "storage/InterrogatorStorageControl.h"
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

using namespace fosd;
using namespace fosd::replay;

namespace {

Calculation::CalculationConfiguration makeHyyConfig() {
    Calculation::CalculationConfiguration cfg;
    cfg.strainCalibration.A = 1.0;
    cfg.strainCalibration.B = 0.0;
    cfg.strainCalibration.calibrationFactor = 1.0;
    for (int i = 0; i < 12; ++i) {
        cfg.strainCalibration.originalWavelength.push_back(1550.0);
        cfg.channelCalibration.channelIndices.push_back(i);
        cfg.channelCalibration.calibrationFactors.push_back(1.0);
        cfg.channelCalibration.calibrationOffsets.push_back(0.0);
    }
    return cfg;
}

core::FrameSnapshotPtr makeHyyFrame(quint64 rev, const QDateTime &ts, double deltaNm) {
    auto wf = std::make_shared<core::WavelengthFrame>();
    wf->sequence = quint32(rev);
    wf->recordCount = 12;
    for (int i = 0; i < 12; ++i) {
        core::WavelengthRecord r;
        r.channel = quint8(i / 6);
        r.sensor = quint8(i % 6);
        r.wavelength = float(1550.0 + deltaNm * (i % 3 + 1) * (i % 2 == 0 ? 1.0 : -0.5));
        wf->records.append(r);
    }
    auto snap = std::make_shared<core::FrameSnapshot>();
    snap->protocolId = QStringLiteral("mp.wavelength");
    snap->revision = rev;
    snap->receivedAtUtc = ts;
    snap->source.transport = core::TransportKind::Udp;
    snap->source.address = QStringLiteral("127.0.0.1");
    snap->source.port = 8000;
    snap->data = wf;
    return snap;
}

core::MeshGeometry makeTestModel() {
    return core::MeshGeometry::fromPoints(
        {{1, {100.0, 200.0, 0.0}}, {2, {250.0, 150.0, 0.0}}});
}

void writeImuCsv(const QString &path, quint8 address, const QList<QPair<qint64, double>> &samples,
                 const QDateTime &originUtc) {
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QStringLiteral("# schema=fosd.imu.v2 session_id=imu_test start_utc=%1\n")
                .arg(originUtc.toString(Qt::ISODateWithMs))
                .toUtf8());
    f.write("ts_utc,address,qw,qx,qy,qz\n");
    for (const auto &entry : samples) {
        const QDateTime ts = originUtc.addMSecs(entry.first);
        const double qw = entry.second;
        const double qx = std::sqrt(std::max(0.0, 1.0 - qw * qw));
        f.write(QStringLiteral("%1,0x%2,%3,%4,0.000000,0.000000\n")
                    .arg(ts.toString(Qt::ISODateWithMs))
                    .arg(address, 2, 16, QLatin1Char('0'))
                    .arg(qw, 0, 'f', 6)
                    .arg(qx, 0, 'f', 6)
                    .toUtf8());
    }
}

void recordInterrogatorSession(const QString &path, storage::StorageFormat format, int frameCount,
                               QVector<core::CalculationResultPtr> *recordedResults = nullptr) {
    Calculation::CalculationControl calc;
    QSignalSpy cfgSpy(&calc, &Calculation::CalculationControl::configurationAccepted);
    QSignalSpy modelSpy(&calc, &Calculation::CalculationControl::modelAccepted);
    QSignalSpy resSpy(&calc, &Calculation::CalculationControl::resultReady);
    QSignalSpy started(&calc.interrogatorStorage(), &storage::InterrogatorStorageControl::started);
    QSignalSpy stopped(&calc.interrogatorStorage(), &storage::InterrogatorStorageControl::stopped);

    QVERIFY(calc.selectReconstructionMethod(Calculation::ReconstructionMethod::HyyIfe) > 0);
    calc.setConfiguration(makeHyyConfig());
    QTRY_COMPARE(cfgSpy.count(), 1);
    calc.setModel(makeTestModel());
    QTRY_COMPARE(modelSpy.count(), 1);

    storage::InterrogatorStorageConfig sc;
    sc.path = path;
    sc.format = format;
    sc.precision = storage::PrecisionMode::Full;
    sc.fields = storage::InterrogatorField::Source | storage::InterrogatorField::Wavelength |
                storage::InterrogatorField::Strain | storage::InterrogatorField::NodeDof;
    calc.interrogatorStorage().start(sc);
    QTRY_COMPARE(started.count(), 1);

    const QDateTime t0 = QDateTime::fromString(QStringLiteral("2026-12-26T00:00:00.000Z"),
                                               Qt::ISODateWithMs);
    for (int i = 0; i < frameCount; ++i) {
        calc.submitFrame(makeHyyFrame(quint64(i + 1), t0.addMSecs(i * 20), 0.05 * (i + 1)));
    }
    QTRY_COMPARE_WITH_TIMEOUT(resSpy.count(), frameCount, 15000);
    if (recordedResults) {
        for (const auto &args : resSpy)
            recordedResults->append(args[0].value<core::CalculationResultPtr>());
    }
    calc.interrogatorStorage().stop();
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 10000);
}

} // namespace

class ReplayTests final : public QObject {
    Q_OBJECT
private slots:
    void csvRoundTripAndRandomSeek() {
        ParameterTestIsolation iso;
        iso.reset();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString csvPath = dir.filePath(QStringLiteral("interrogator.csv"));
        recordInterrogatorSession(csvPath, storage::StorageFormat::Csv, 12);

        QString err;
        auto reader = createReplayReader(csvPath, &err);
        QVERIFY2(reader && reader->open(csvPath, &err), qPrintable(err));
        const auto &meta = reader->meta();
        QCOMPARE(meta.kind, ReplaySourceKind::Interrogator);
        QCOMPARE(meta.algorithmId, QStringLiteral("HYY.IFE"));
        QCOMPARE(meta.frameCount, qint64(12));
        QCOMPARE(meta.wavelengthCount, 12);
        QCOMPARE(meta.strainCount, 12);
        QVERIFY(meta.hasNodeDof && meta.dofCount > 0);
        QCOMPARE(meta.wavelengthLabels.first(), QStringLiteral("wl_c0s0"));

        ReplayFrame last, first, mid;
        QVERIFY(reader->readFrameAt(11, &last, &err));
        QVERIFY(reader->readFrameAt(0, &first, &err));
        QVERIFY(reader->readFrameAt(5, &mid, &err));
        QVERIFY(last.timestampMs > mid.timestampMs);
        QVERIFY(mid.timestampMs > first.timestampMs);
        QCOMPARE(reader->findIndexByTime(mid.timestampMs), qint64(5));
        QCOMPARE(reader->findIndexByTime(mid.timestampMs - 5), qint64(5));
        QCOMPARE(reader->findIndexByTime(last.timestampMs + 500), qint64(11));

        // Reject legacy non-v2 CSV.
        const QString legacy = dir.filePath(QStringLiteral("legacy.csv"));
        QFile lf(legacy);
        QVERIFY(lf.open(QIODevice::WriteOnly));
        lf.write("frame,ch,wl\n1,0,1550.0\n");
        lf.close();
        QVERIFY(!createReplayReader(legacy, &err));
    }

    void csvNaNAndInfParsing() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString csvPath = dir.filePath(QStringLiteral("special.csv"));
        QFile f(csvPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("# schema=fosd.interrogator.v2 session_id=s1 start_utc=2026-12-26T00:00:00.000Z\n");
        f.write("ts_ms,wl_c0s0,wl_c0s1,wl_c0s2\n");
        f.write("100,NaN,Inf,-Inf\n");
        f.close();

        CsvReplayReader reader;
        QString err;
        QVERIFY2(reader.open(csvPath, &err), qPrintable(err));
        QCOMPARE(reader.meta().startTimestampMs, qint64(100));
        ReplayFrame frame;
        QVERIFY(reader.readFrameAt(0, &frame, &err));
        QVERIFY(std::isnan(frame.wavelengths[0]));
        QVERIFY(std::isinf(frame.wavelengths[1]) && frame.wavelengths[1] > 0);
        QVERIFY(std::isinf(frame.wavelengths[2]) && frame.wavelengths[2] < 0);
    }

    void sqlitePageCacheCrossing() {
        ParameterTestIsolation iso;
        iso.reset();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("interrogator.sqlite"));
        recordInterrogatorSession(dbPath, storage::StorageFormat::SQLite, 300);

        QString err;
        auto reader = createReplayReader(dbPath, &err);
        QVERIFY2(reader && reader->open(dbPath, &err), qPrintable(err));
        QCOMPARE(reader->meta().frameCount, qint64(300));
        ReplayFrame f0, f260, f10, f299;
        QVERIFY(reader->readFrameAt(0, &f0, &err));
        QVERIFY(reader->readFrameAt(260, &f260, &err));
        QVERIFY(reader->readFrameAt(10, &f10, &err));
        QVERIFY(reader->readFrameAt(299, &f299, &err));
        QVERIFY(f260.timestampMs > f10.timestampMs);
        QVERIFY(f299.timestampMs > f260.timestampMs);
        QCOMPARE(reader->findIndexByTime(f260.timestampMs), qint64(260));
    }

    void imuCsvStrictZohAlignment() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDateTime t0 = QDateTime::fromString(QStringLiteral("2026-12-26T00:00:00.000Z"),
                                                   Qt::ISODateWithMs);
        for (quint8 addr = 0x50; addr <= 0x57; ++addr) {
            const qint64 startOffset = (addr == 0x57) ? 50 : 0;
            QList<QPair<qint64, double>> samples;
            samples.append({startOffset, addr == 0x50 ? 0.90 : 1.0});
            samples.append({startOffset + 100, addr == 0x50 ? 0.70 : 0.98});
            writeImuCsv(dir.filePath(QStringLiteral("imu_0x%1.csv").arg(addr, 2, 16, QLatin1Char('0'))),
                        addr, samples, t0);
        }

        const QString basePath = dir.filePath(QStringLiteral("imu.csv"));
        QString err;
        auto reader = createReplayReader(basePath, &err);
        QVERIFY2(reader && reader->open(basePath, &err), qPrintable(err));
        QCOMPARE(reader->meta().kind, ReplaySourceKind::Imu);
        QCOMPARE(reader->meta().imuAddresses.size(), 8);

        // At t=0ms, 0x57 has no sample yet -> incomplete imuFrame (null).
        ReplayFrame early;
        QVERIFY(reader->readFrameAt(0, &early, &err));
        QCOMPARE(early.timestampMs, qint64(0));
        QCOMPARE(early.imuSamples.size(), 7);
        QVERIFY(!early.imuFrame);

        // At t=50ms, all 8 addresses have samples. ZOH holds 0x50 at 0.90 (NOT interpolated toward 0.70).
        const qint64 idx50 = reader->findIndexByTime(50);
        ReplayFrame at50;
        QVERIFY(reader->readFrameAt(idx50, &at50, &err));
        QVERIFY(at50.imuFrame);
        const auto imu = std::dynamic_pointer_cast<const core::ImuFrame>(at50.imuFrame->data);
        QVERIFY(imu);
        QVERIFY(std::abs(imu->samples[0].quaternionWxyz[0] - 0.90) < 1e-6);
        QVERIFY(std::abs(imu->samples[7].quaternionWxyz[0] - 1.00) < 1e-6);

        // At t=100ms, 0x50 jumps to 0.70 while 0x57 still holds 1.00 until t=150ms.
        const qint64 idx100 = reader->findIndexByTime(100);
        ReplayFrame at100;
        QVERIFY(reader->readFrameAt(idx100, &at100, &err));
        const auto imu100 = std::dynamic_pointer_cast<const core::ImuFrame>(at100.imuFrame->data);
        QVERIFY(std::abs(imu100->samples[0].quaternionWxyz[0] - 0.70) < 1e-6);
        QVERIFY(std::abs(imu100->samples[7].quaternionWxyz[0] - 1.00) < 1e-6);
    }

    void autoModePrioritySelection() {
        ReplayMeta meta;
        meta.kind = ReplaySourceKind::Interrogator;
        meta.algorithmId = QStringLiteral("HYY.IFE");
        meta.hasNodeDof = true;
        meta.hasStrain = true;
        meta.hasWavelength = true;
        QCOMPARE(meta.resolvedMode(ReplayMode::Auto, QStringLiteral("HYY.IFE")),
                 ReplayMode::NodeDof);
        QCOMPARE(meta.resolvedMode(ReplayMode::Auto, QStringLiteral("FBG.Wing3")),
                 ReplayMode::Strain);
        meta.hasStrain = false;
        QCOMPARE(meta.resolvedMode(ReplayMode::Auto, QStringLiteral("FBG.Wing3")),
                 ReplayMode::Wavelength);
    }

    void dispatchAllThreePathsAndStorageIsolation() {
        ParameterTestIsolation iso;
        iso.reset();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString csvPath = dir.filePath(QStringLiteral("three_paths.csv"));
        QVector<core::CalculationResultPtr> recorded;
        recordInterrogatorSession(csvPath, storage::StorageFormat::Csv, 3, &recorded);
        QCOMPARE(recorded.size(), 3);

        // New CalculationControl WITHOUT live calibration exercises offline NodeDof & Strain,
        // and WITH calibration exercises Wavelength.
        Calculation::CalculationControl calc;
        QSignalSpy modelSpy(&calc, &Calculation::CalculationControl::modelAccepted);
        QSignalSpy cfgSpy(&calc, &Calculation::CalculationControl::configurationAccepted);
        QSignalSpy resSpy(&calc, &Calculation::CalculationControl::resultReady);
        QVERIFY(calc.selectReconstructionMethod(Calculation::ReconstructionMethod::HyyIfe) > 0);
        calc.setModel(makeTestModel());
        QTRY_COMPARE(modelSpy.count(), 1);

        // Start live storage to verify replay injection writes ZERO rows.
        const QString guardPath = dir.filePath(QStringLiteral("should_stay_empty.csv"));
        QSignalSpy started(&calc.interrogatorStorage(), &storage::InterrogatorStorageControl::started);
        QSignalSpy stopped(&calc.interrogatorStorage(), &storage::InterrogatorStorageControl::stopped);
        storage::InterrogatorStorageConfig sc;
        QSignalSpy writes(&calc.interrogatorStorage(), &storage::InterrogatorStorageControl::batchWritten);
        QSignalSpy errors(&calc.interrogatorStorage(), &storage::InterrogatorStorageControl::errorOccurred);
        sc.path = guardPath;
        sc.format = storage::StorageFormat::Csv;
        sc.fields = storage::InterrogatorField::Source | storage::InterrogatorField::NodeDof;
        calc.interrogatorStorage().start(sc);
        QTRY_COMPARE(started.count(), 1);

        ReplayControl replay(&calc);
        QString err;
        QVERIFY2(replay.load(csvPath, &err), qPrintable(err));

        const auto checkReplay = [&](const core::CalculationResultPtr &result, double tolerance) {
            QVERIFY(result && recorded.first() && recorded.first()->meshGeometry);
            const auto &mesh = *recorded.first()->meshGeometry;
            QVERIFY(core::DeformationResultAccessor::hasFullDisplacements(*result, mesh.vertexCount()));
            for (const auto id : mesh.pointIds) {
                std::array<double, 3> actual{}, expected{};
                QVERIFY(core::DeformationResultAccessor::displacementById(*result, id, actual));
                QVERIFY(core::DeformationResultAccessor::displacementById(*recorded.first(), id, expected));
                for (int axis = 0; axis < 3; ++axis)
                    QVERIFY(std::abs(actual[axis] - expected[axis]) < tolerance);
            }
        };

        // 1. NodeDof path (works offline without calibration).
        replay.setMode(ReplayMode::NodeDof);
        QTRY_COMPARE(resSpy.count(), 1);
        checkReplay(resSpy.takeFirst()[0].value<core::CalculationResultPtr>(), 1e-6);

        // 2. Strain path (skips calibration).
        replay.setMode(ReplayMode::Strain);
        QTRY_COMPARE(resSpy.count(), 1);
        checkReplay(resSpy.takeFirst()[0].value<core::CalculationResultPtr>(), 1e-6);

        // 3. Wavelength path (full pipeline with calibration).
        calc.setConfiguration(makeHyyConfig());
        QTRY_COMPARE(cfgSpy.count(), 1);
        replay.setMode(ReplayMode::Wavelength);
        QTRY_COMPARE(resSpy.count(), 1);
        checkReplay(resSpy.takeFirst()[0].value<core::CalculationResultPtr>(), 1e-3);

        calc.interrogatorStorage().stop();
        QTRY_COMPARE(stopped.count(), 1);
        QCOMPARE(writes.count(), 0);
        QCOMPARE(errors.count(), 0);
        QVERIFY(!QFileInfo::exists(guardPath) || QFileInfo(guardPath).size() == 0);
    }

    void clockSpeedPauseAndLoop() {
        ReplayClock clock;
        clock.setDurationMs(200);
        clock.setSpeed(4.0);
        clock.setLoop(true);
        QSignalSpy tickSpy(&clock, &ReplayClock::tick);
        clock.start();
        QTest::qWait(80);
        clock.pause();
        const qint64 pausedAt = clock.positionMs();
        QVERIFY(pausedAt >= 0 && pausedAt <= 200);
        QVERIFY(tickSpy.count() > 0);
        QTest::qWait(50);
        QCOMPARE(clock.positionMs(), pausedAt);
        clock.stop();
        QCOMPARE(clock.positionMs(), qint64(0));
    }
};

QTEST_MAIN(ReplayTests)
#include "replay_tests.moc"
