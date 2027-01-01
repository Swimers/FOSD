#include "ParameterTestIsolation.h"
#include "calculation/CalculationControl.h"
#include "calculation/fbg/HYYIFE.h"
#include "storage/ImuStorageControl.h"
#include "storage/InterrogatorStorageControl.h"
#include "storage/formats/ImuFormat.h"
#include "storage/formats/InterrogatorFormat.h"
#include "storage/session/ImuAddressRouter.h"
#include "storage/session/InterrogatorFrameAssembler.h"
#include "storage/writers/CsvWriter.h"
#include "storage/writers/SQLiteWriter.h"
#include "storage/writers/StorageWriterFactory.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <QtTest>
#include <cmath>

using namespace fosd;
using namespace fosd::storage;

namespace {

core::FrameSnapshotPtr makeWavelengthFrame(quint64 rev, int count, const QDateTime &ts,
                                           double baseWl = 1540.0) {
    auto wf = std::make_shared<core::WavelengthFrame>();
    wf->sequence = quint32(rev);
    wf->recordCount = count;
    wf->records.reserve(count);
    for (int i = 0; i < count; ++i) {
        core::WavelengthRecord r;
        r.channel = quint8(i / 6 + 1);
        r.sensor = quint8(i % 6 + 1);
        r.wavelength = baseWl + i * 0.5 + rev * 0.0012;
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

core::CalibratedDataPtr makeCalibrated(const core::FrameSnapshotPtr &src, int count) {
    auto cal = std::make_shared<core::CalibratedData>();
    cal->sourceFrame = src;
    cal->configurationRevision = 1;
    cal->calibratedStrains.resize(count);
    cal->selectedStrains.resize(count);
    cal->sourceIndices.resize(count);
    for (int i = 0; i < count; ++i) {
        cal->calibratedStrains[i] = 10.0 + i * 0.5 + src->revision * 0.1;
        cal->selectedStrains[i] = cal->calibratedStrains[i];
        cal->sourceIndices[i] = i;
    }
    return cal;
}

core::CalculationResultPtr makeResult(const core::FrameSnapshotPtr &src, int dofs) {
    auto res = std::make_shared<core::CalculationResult>();
    res->sourceFrame = src;
    res->algorithmId = QStringLiteral("HYY.IFE");
    res->revision = src->revision;
    res->nodeDofs.resize(dofs);
    for (int i = 0; i < dofs; ++i)
        res->nodeDofs[i] = 0.001 * (i + 1) + src->revision * 0.0001;
    return res;
}

core::ImuQuaternionSample makeImuSample(quint8 addr, const QDateTime &ts, double w = 1.0) {
    core::ImuQuaternionSample s;
    s.address = addr;
    s.quaternionWxyz = {{w, 0.01, -0.02, 0.03}};
    s.receivedAtUtc = ts;
    return s;
}

QStringList readSqlTables(const QString &path) {
    const QString conn = QUuid::createUuid().toString();
    QStringList tables;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery q(db);
            q.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' ORDER BY name"));
            while (q.next())
                tables.append(q.value(0).toString());
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return tables;
}

int countSqlRows(const QString &path, const QString &table) {
    const QString conn = QUuid::createUuid().toString();
    int count = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT COUNT(*) FROM \"%1\"").arg(table)) && q.next())
                count = q.value(0).toInt();
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return count;
}

} // namespace

class StorageTests final : public QObject {
    Q_OBJECT
    ParameterTestIsolation m_isolation;

private slots:
    void init() {
        m_isolation.reset();
    }

    void interrogatorSingleRowCsvAndCompression() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDateTime t0 = QDateTime::currentDateTimeUtc();
        constexpr int sensors = 30;
        constexpr int frames = 100;
        constexpr int dofs = 18;

        // 1. Full 1-frame = 1-row CSV compression check (30 wl + 30 eps + 18 dof + source + ts_ms).
        InterrogatorRowLayout layout;
        layout.fields = InterrogatorField::Source | InterrogatorField::Wavelength |
                        InterrogatorField::Strain | InterrogatorField::NodeDof;
        layout.precision = PrecisionMode::Compact;
        layout.wavelengthCount = sensors;
        layout.strainCount = sensors;
        layout.dofCount = dofs;
        layout.algorithmId = QStringLiteral("HYY.IFE");
        for (int i = 0; i < sensors; ++i)
            layout.wavelengthLabels.append(QStringLiteral("wl_c%1s%2").arg(i / 6 + 1).arg(i % 6 + 1));

        const QString csvPath = dir.filePath(QStringLiteral("compact.csv"));
        CsvWriter writer;
        QString error;
        const auto schema = buildInterrogatorSchema(QStringLiteral("sess-1"), t0, layout);
        QVERIFY2(writer.open(csvPath, schema, &error), qPrintable(error));

        QVector<StorageRecord> batch;
        batch.reserve(frames);
        for (int f = 1; f <= frames; ++f) {
            auto snap = makeWavelengthFrame(quint64(f), sensors, t0.addMSecs(f * 10));
            InterrogatorRowData rowData{f * 10, snap, makeCalibrated(snap, sensors),
                                        makeInterrogatorDofPayload(makeResult(snap, dofs))};
            StorageRecord rec;
            QVERIFY2(formatInterrogatorRow(layout, rowData, &rec, &error), qPrintable(error));
            batch.append(std::move(rec));
        }
        QVERIFY2(writer.write(batch, &error), qPrintable(error));
        writer.close();

        QFile file(csvPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray metaLine = file.readLine();
        const QByteArray header = file.readLine();
        QVERIFY(metaLine.startsWith("# schema=fosd.interrogator.v2"));
        QVERIFY(header.startsWith("ts_ms,source,wl_c1s1,"));
        QVERIFY(header.contains("eps_0"));
        QVERIFY(header.contains("dof_0"));

        int dataRows = 0;
        while (!file.atEnd()) {
            if (!file.readLine().trimmed().isEmpty())
                ++dataRows;
        }
        QCOMPARE(dataRows, frames);
        const qint64 csvBytes = QFileInfo(csvPath).size();
        qInfo() << "30-sensor 100-frame compact CSV size (bytes):" << csvBytes;
        // 100 frames of 30 sensors + 30 strains + 18 DOFs should be well under 100 KB (~65 KB).
        QVERIFY2(csvBytes < 100 * 1024,
                 qPrintable(QStringLiteral("Unexpected size: %1").arg(csvBytes)));

        // 2. Live InterrogatorStorageControl async session (Source | Wavelength).
        QThread thread;
        thread.start();
        {
            InterrogatorStorageControl ctrl(thread);
            QSignalSpy started(&ctrl, &InterrogatorStorageControl::started);
            QSignalSpy stopped(&ctrl, &InterrogatorStorageControl::stopped);
            QSignalSpy errors(&ctrl, &InterrogatorStorageControl::errorOccurred);
            InterrogatorStorageConfig cfg;
            cfg.format = StorageFormat::Csv;
            cfg.precision = PrecisionMode::Compact;
            cfg.fields = InterrogatorField::Source | InterrogatorField::Wavelength;
            cfg.path = dir.filePath(QStringLiteral("live.csv"));
            ctrl.start(cfg);
            QTRY_COMPARE(started.count(), 1);
            for (int f = 1; f <= 5; ++f)
                ctrl.writeWavelengthFrame(makeWavelengthFrame(quint64(f), sensors, t0.addMSecs(f * 10)));
            ctrl.stop();
            QTRY_COMPARE(stopped.count(), 1);
            QCOMPARE(errors.count(), 0);
            QVERIFY(QFileInfo(cfg.path).size() > 0);
        }
        thread.quit();
        thread.wait();
    }

    void assemblerCorrelatesStagedPayloadsIntoOneRow() {
        InterrogatorFrameAssembler assembler;
        const InterrogatorFields fields = InterrogatorField::Source |
                                          InterrogatorField::Wavelength |
                                          InterrogatorField::Strain | InterrogatorField::NodeDof;
        assembler.reset(fields);
        const QDateTime t0 = QDateTime::currentDateTimeUtc();
        auto f1 = makeWavelengthFrame(1, 4, t0.addMSecs(15));
        QVERIFY(assembler.addWavelengthFrame(f1, t0).isEmpty());
        QVERIFY(assembler.addCalibratedData(makeCalibrated(f1, 4), t0).isEmpty());
        auto ready = assembler.addDofPayload(makeInterrogatorDofPayload(makeResult(f1, 6)), t0);
        QCOMPARE(ready.size(), 1);
        QVERIFY(assembler.isComplete(ready[0]));
        QCOMPARE(ready[0].timestampMs, qint64(15));

        InterrogatorRowLayout layout;
        layout.fields = fields;
        layout.precision = PrecisionMode::Compact;
        layout.wavelengthCount = 4;
        layout.strainCount = 4;
        layout.dofCount = 6;
        StorageRecord rec;
        QString error;
        QVERIFY2(formatInterrogatorRow(layout, ready[0], &rec, &error), qPrintable(error));
        QCOMPARE(rec.values.size(), 1 + 1 + 4 + 4 + 6);
    }

    void pendingDofsDoNotRetainMeshResult() {
        InterrogatorFrameAssembler assembler;
        InterrogatorRowLayout layout;
        layout.fields = InterrogatorField::Strain | InterrogatorField::NodeDof;
        layout.strainCount = 2;
        layout.dofCount = 3;
        layout.algorithmId = QStringLiteral("HYY.IFE");
        assembler.reset(layout.fields);
        const auto start = QDateTime::currentDateTimeUtc();
        const auto frame = makeWavelengthFrame(7, 2, start.addMSecs(35));
        auto result = std::make_shared<core::CalculationResult>();
        result->sourceFrame = frame;
        result->algorithmId = layout.algorithmId;
        result->nodeDofs = {0.125, -0.25, 0.5};
        result->flatDisplacementsMm.resize(3 * 10000, 1.0);
        const std::weak_ptr<const core::CalculationResult> weak = result;
        QVERIFY(assembler.addDofPayload(makeInterrogatorDofPayload(result), start).isEmpty());
        result.reset();
        QVERIFY(weak.expired());

        const auto rows = assembler.addCalibratedData(makeCalibrated(frame, 2), start);
        QCOMPARE(rows.size(), 1);
        const auto &row = rows.first();
        QVERIFY(assembler.isComplete(row) && row.dofPayload);
        QCOMPARE(row.dofPayload->sourceFrame, frame);
        QCOMPARE(row.dofPayload->algorithmId, layout.algorithmId);
        StorageRecord record;
        QString error;
        QVERIFY2(formatInterrogatorRow(layout, row, &record, &error), qPrintable(error));
        QCOMPARE(record.values.size(), 6);
        QCOMPARE(record.values[0].toLongLong(), qint64(35));
        QCOMPARE(record.values[1].toDouble(), 10.7);
        QCOMPARE(record.values[2].toDouble(), 11.2);
        QCOMPARE(record.values[3].toDouble(), 0.125);
        QCOMPARE(record.values[4].toDouble(), -0.25);
        QCOMPARE(record.values[5].toDouble(), 0.5);
    }

    void replayDoesNotEmitLiveSignalsOrRecordRows() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        using Worker = Calculation::detail::CalculationWorker;
        Worker worker({}, std::make_shared<core::CalculationRepository>(),
                      [] { return std::make_unique<Calculation::HYYIFE>(); }, {});
        worker.initialize();
        Calculation::CalculationConfiguration config;
        config.strainCalibration.originalWavelength.assign(12, 1540.0);
        config.strainCalibration.calibrationFactor = 1.0;
        config.strainCalibration.A = 1.0;
        for (int i = 0; i < 12; ++i) {
            config.channelCalibration.channelIndices.push_back(i);
            config.channelCalibration.calibrationFactors.push_back(1.0);
        }
        worker.configure(config);
        worker.setModel(std::make_shared<const core::MeshGeometry>(
            core::MeshGeometry::fromPoints({{7, {200.0, 0.0, 0.0}}})));
        QSignalSpy results(&worker, &Worker::resultReady);
        QSignalSpy live(&worker, &Worker::liveResultReady);
        QSignalSpy liveStrains(&worker, &Worker::liveCalibratedReady);
        storage::detail::InterrogatorStorageWorker recorder(createStorageWriter);
        connect(&worker, &Worker::liveResultReady, &recorder,
                &storage::detail::InterrogatorStorageWorker::writeResult);
        connect(&worker, &Worker::liveCalibratedReady, &recorder,
                &storage::detail::InterrogatorStorageWorker::writeCalibratedData);
        InterrogatorStorageConfig recording;
        recording.path = dir.filePath(QStringLiteral("replay.csv"));
        recording.format = StorageFormat::Csv;
        recording.fields = InterrogatorField::Strain | InterrogatorField::NodeDof;
        recorder.start(recording);
        QVERIFY(recorder.isActive());
        const auto start = recorder.startUtc();
        worker.processReplayFrame(makeWavelengthFrame(1, 12, start));
        worker.processReplayStrain(makeWavelengthFrame(2, 12, start), QVector<double>(12, 1e-4));
        worker.processReplayDofs(makeWavelengthFrame(3, 12, start), QStringLiteral("HYY.IFE"),
                                 QVector<double>(20, 1e-3));
        recorder.stop();
        QCOMPARE(results.count(), 3);
        QCOMPARE(live.count(), 0);
        QCOMPARE(liveStrains.count(), 0);
        QCOMPARE(recorder.writtenRows(), quint64(0));
        QVERIFY(!QFileInfo::exists(recording.path) || QFileInfo(recording.path).size() == 0);

        // Positive control for signal wiring and recording.
        recording.path = dir.filePath(QStringLiteral("live.csv"));
        recorder.start(recording);
        worker.processFrame(makeWavelengthFrame(4, 12, recorder.startUtc()));
        recorder.stop();
        QCOMPARE(live.count(), 1);
        QCOMPARE(liveStrains.count(), 1);
        QCOMPARE(recorder.writtenRows(), quint64(1));
    }

    void interrogatorSqliteAndLegacyRejection() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("interrogator.sqlite"));
        const QDateTime t0 = QDateTime::currentDateTimeUtc();

        InterrogatorRowLayout layout;
        layout.fields = InterrogatorField::Wavelength | InterrogatorField::Strain |
                        InterrogatorField::NodeDof;
        layout.precision = PrecisionMode::Compact;
        layout.wavelengthCount = 30;
        layout.strainCount = 30;
        layout.dofCount = 12;
        layout.algorithmId = QStringLiteral("HYY.IFE");

        auto schema = buildInterrogatorSchema(QStringLiteral("s1"), t0, layout);
        SQLiteWriter writer;
        QString error;
        QVERIFY2(writer.open(dbPath, schema, &error), qPrintable(error));
        QVector<StorageRecord> batch;
        for (int f = 1; f <= 50; ++f) {
            auto snap = makeWavelengthFrame(quint64(f), 30, t0.addMSecs(f * 10));
            InterrogatorRowData rowData{f * 10, snap, makeCalibrated(snap, 30),
                                        makeInterrogatorDofPayload(makeResult(snap, 12))};
            StorageRecord rec;
            QVERIFY2(formatInterrogatorRow(layout, rowData, &rec, &error), qPrintable(error));
            batch.append(rec);
        }
        QVERIFY2(writer.write(batch, &error), qPrintable(error));
        writer.close();

        QVERIFY(readSqlTables(dbPath).contains(QStringLiteral("session_meta")));
        QCOMPARE(countSqlRows(dbPath, QStringLiteral("interrogator_frames")), 50);

        // Reject legacy CSV header.
        const QString legacyCsv = dir.filePath(QStringLiteral("legacy.csv"));
        QFile f(legacyCsv);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("session_id,data_type,stage,protocol_id\n");
        f.close();
        CsvWriter csv;
        QVERIFY(!csv.open(legacyCsv, schema, &error));
        QVERIFY(error.contains(QStringLiteral("schema")));

        // Reject legacy SQLite fosd_records table.
        const QString legacyDb = dir.filePath(QStringLiteral("legacy.sqlite"));
        const QString conn = QUuid::createUuid().toString();
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(legacyDb);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(QStringLiteral("CREATE TABLE fosd_records (record_id INTEGER PRIMARY KEY)")));
        }
        QSqlDatabase::removeDatabase(conn);
        QVERIFY(!writer.open(legacyDb, schema, &error));
        QVERIFY(error.contains(QStringLiteral("legacy")));
    }

    void imuAsyncPerAddressCsvAndSqlite() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDateTime t0 = QDateTime::currentDateTimeUtc();

        // 1. CSV mode: separate files per address, unaligned timestamps.
        {
            QThread thread;
            thread.start();
            ImuStorageControl ctrl(thread);
            QSignalSpy started(&ctrl, &ImuStorageControl::started);
            QSignalSpy stopped(&ctrl, &ImuStorageControl::stopped);
            QSignalSpy errors(&ctrl, &ImuStorageControl::errorOccurred);

            ImuStorageConfig cfg;
            cfg.format = StorageFormat::Csv;
            cfg.precision = PrecisionMode::Compact;
            cfg.fields = ImuField::Address | ImuField::Quaternion;
            cfg.path = dir.filePath(QStringLiteral("imu.csv"));
            ctrl.start(cfg);
            QTRY_COMPARE(started.count(), 1);

            ctrl.writeSample(makeImuSample(0x50, t0.addMSecs(10), 1.0));
            ctrl.writeSample(makeImuSample(0x52, t0.addMSecs(17), 0.99));
            ctrl.writeSample(makeImuSample(0x50, t0.addMSecs(25), 0.98));
            ctrl.stop();
            QTRY_COMPARE(stopped.count(), 1);
            QCOMPARE(errors.count(), 0);

            const QString p50 = dir.filePath(QStringLiteral("imu_0x50.csv"));
            const QString p51 = dir.filePath(QStringLiteral("imu_0x51.csv"));
            const QString p52 = dir.filePath(QStringLiteral("imu_0x52.csv"));
            QVERIFY(QFileInfo::exists(p50));
            QVERIFY(!QFileInfo::exists(p51)); // No empty file for silent address.
            QVERIFY(QFileInfo::exists(p52));

            QFile f50(p50);
            QVERIFY(f50.open(QIODevice::ReadOnly));
            QVERIFY(f50.readLine().startsWith("# schema=fosd.imu.v2"));
            QCOMPARE(f50.readLine(), QByteArray("ts_utc,address,qw,qx,qy,qz\n"));
            int rows50 = 0;
            while (!f50.atEnd())
                if (!f50.readLine().trimmed().isEmpty())
                    ++rows50;
            QCOMPARE(rows50, 2);

            thread.quit();
            thread.wait();
        }

        // 2. SQLite mode: single file, separate tables imu_0x50 / imu_0x52.
        {
            QThread thread;
            thread.start();
            ImuStorageControl ctrl(thread);
            QSignalSpy started(&ctrl, &ImuStorageControl::started);
            QSignalSpy stopped(&ctrl, &ImuStorageControl::stopped);
            QSignalSpy errors(&ctrl, &ImuStorageControl::errorOccurred);

            ImuStorageConfig cfg;
            cfg.format = StorageFormat::SQLite;
            cfg.precision = PrecisionMode::Compact;
            cfg.fields = ImuField::Address | ImuField::Quaternion;
            cfg.path = dir.filePath(QStringLiteral("imu.sqlite"));
            ctrl.start(cfg);
            QTRY_COMPARE(started.count(), 1);

            ctrl.writeSample(makeImuSample(0x50, t0.addMSecs(10)));
            ctrl.writeSample(makeImuSample(0x52, t0.addMSecs(14)));
            ctrl.writeSample(makeImuSample(0x50, t0.addMSecs(30)));
            ctrl.stop();
            QTRY_COMPARE(stopped.count(), 1);
            QCOMPARE(errors.count(), 0);

            const auto tables = readSqlTables(cfg.path);
            QVERIFY(tables.contains(QStringLiteral("session_meta")));
            QVERIFY(tables.contains(QStringLiteral("imu_0x50")));
            QVERIFY(tables.contains(QStringLiteral("imu_0x52")));
            QCOMPARE(countSqlRows(cfg.path, QStringLiteral("imu_0x50")), 2);
            QCOMPARE(countSqlRows(cfg.path, QStringLiteral("imu_0x52")), 1);

            thread.quit();
            thread.wait();
        }
    }

    void timestampOnlyModeWorks() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QThread thread;
        thread.start();
        {
            InterrogatorStorageControl ctrl(thread);
            QSignalSpy started(&ctrl, &InterrogatorStorageControl::started);
            QSignalSpy stopped(&ctrl, &InterrogatorStorageControl::stopped);
            InterrogatorStorageConfig cfg;
            cfg.format = StorageFormat::Csv;
            cfg.fields = InterrogatorFields(); // timestamp only
            cfg.path = dir.filePath(QStringLiteral("ts_only.csv"));
            ctrl.start(cfg);
            QTRY_COMPARE(started.count(), 1);
            const QDateTime t0 = QDateTime::currentDateTimeUtc();
            ctrl.writeWavelengthFrame(makeWavelengthFrame(1, 4, t0.addMSecs(5)));
            ctrl.stop();
            QTRY_COMPARE(stopped.count(), 1);

            QFile f(cfg.path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.readLine().startsWith("# schema=fosd.interrogator.v2"));
            QCOMPARE(f.readLine(), QByteArray("ts_ms\n"));
            QVERIFY(!f.readLine().trimmed().isEmpty());
        }
        thread.quit();
        thread.wait();
    }
};

QTEST_GUILESS_MAIN(StorageTests)
#include "storage_tests.moc"
