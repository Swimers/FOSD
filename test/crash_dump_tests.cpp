#include <QtTest>
#include <QProcess>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#ifndef FOSD_CRASH_PROBE_PATH
#define FOSD_CRASH_PROBE_PATH "fosd_crash_probe"
#endif
class CrashDumpTests : public QObject { Q_OBJECT
    bool run(const QString &mode, QTemporaryDir &d) { QDir().mkpath(d.path()+"/logs"); QDir().mkpath(d.path()+"/CrashDumps"); QProcessEnvironment e=QProcessEnvironment::systemEnvironment(); e.insert("FOSD_LOG_DIR",d.path()+"/logs"); e.insert("FOSD_CRASH_DUMP_DIR",d.path()+"/CrashDumps"); QProcess p; p.setProcessEnvironment(e); p.start(QStringLiteral(FOSD_CRASH_PROBE_PATH), mode.split(' ', Qt::SkipEmptyParts)); if(!p.waitForFinished(15000)) return false; return p.exitStatus()==QProcess::CrashExit || p.exitCode()!=0; }
    void verifyDump(const QString &dir) { QDir d(dir); const auto files=d.entryList({"*.dmp"},QDir::Files); QVERIFY(!files.isEmpty()); QFile f(d.filePath(files.first())); QVERIFY(f.size()>64); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.read(4),QByteArray("MDMP",4)); QVERIFY(QFileInfo::exists(d.filePath("last_crash.marker"))); }
private slots:
    void testAccessViolationGeneratesValidMiniDump(){QTemporaryDir d;QVERIFY(d.isValid());QVERIFY(run("--mode=access_violation",d));verifyDump(d.path()+"/CrashDumps");}
    void testTerminateGeneratesValidMiniDump(){QTemporaryDir d;QVERIFY(d.isValid());QVERIFY(run("--mode=terminate",d));verifyDump(d.path()+"/CrashDumps");}
    void testMaxCrashDumpsPruning(){QTemporaryDir d;QVERIFY(d.isValid());for(int i=0;i<4;i++){QVERIFY(run("--mode=access_violation --max-dumps=2",d));QTest::qWait(1100);}QVERIFY(QDir(d.path()+"/CrashDumps").entryList({"*.dmp"},QDir::Files).size()<=3);}
};
QTEST_MAIN(CrashDumpTests)
#include "crash_dump_tests.moc"
