#include "logging/LoggingControl.h"
#include "logging/core/AsyncLogDispatcher.h"
#include "logging/core/RotatingFileSink.h"
#include "logging/diagnostics/DiagnosticBundler.h"
#include "logging/diagnostics/LogSanitizer.h"
#include "logging/interfaces/LogCategories.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <thread>
#include <vector>

using namespace fosd::logging;

namespace {

QString readLogFiles(const QString &directory)
{
    QString result;
    const QDir dir(directory);
    const QStringList names = dir.entryList({QStringLiteral("*.log")}, QDir::Files,
                                            QDir::Name);
    for (const QString &name : names) {
        QFile file(dir.filePath(name));
        if (file.open(QIODevice::ReadOnly))
            result += QString::fromUtf8(file.readAll());
    }
    return result;
}

std::atomic<int> g_spyCount{0};
QString g_spyMessage;

void spyMessageHandler(QtMsgType, const QMessageLogContext &, const QString &message)
{
    g_spyMessage = message;
    g_spyCount.fetch_add(1);
}

} // namespace

class LoggingTests final : public QObject
{
    Q_OBJECT

private slots:
    void testFormatLevelCategoryAndHandlerRestore();
    void testSizeAndDailyRotationWithRetention();
    void testMultithreadedConcurrencyAndBackpressure();
    void testThrottledMacro();
    void testSanitizerComprehensive();
    void testDiagnosticZipIntegrityAndExclusion();
};

void LoggingTests::testFormatLevelCategoryAndHandlerRestore()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    g_spyCount.store(0);
    g_spyMessage.clear();
    qInstallMessageHandler(spyMessageHandler);

    LoggingSettings settings;
    settings.directory = temporary.path();
    settings.minLevel = LogLevel::Info;
    settings.categoryRules = QStringLiteral("fosd.comm.debug=false");

    LoggingControl &control = LoggingControl::instance();
    QVERIFY(control.initialize(settings));

    qCDebug(fosdApp) << "SHOULD_NOT_APPEAR";
    qCInfo(fosdApp) << "HELLO_INFO_MSG";
    qCWarning(fosdCalc) << "HELLO_WARN_MSG";
    qCCritical(fosdStorage) << "HELLO_CRIT_MSG";
    control.flush();

    const QString text = readLogFiles(temporary.path());
    QVERIFY(!text.contains(QStringLiteral("SHOULD_NOT_APPEAR")));
    QVERIFY(text.contains(QStringLiteral("HELLO_INFO_MSG")));
    QVERIFY(text.contains(QStringLiteral("HELLO_WARN_MSG")));
    QVERIFY(text.contains(QStringLiteral("HELLO_CRIT_MSG")));
    QVERIFY(text.contains(QStringLiteral("[INFO]")));
    QVERIFY(text.contains(QStringLiteral("[WARNING]")));
    QVERIFY(text.contains(QStringLiteral("[CRITICAL]")));
    QVERIFY(text.contains(QStringLiteral("[tid:")));
    QVERIFY(text.contains(QStringLiteral("[fosd.app]")));
    QVERIFY(text.contains(QStringLiteral("[fosd.calc]")));
    QVERIFY(text.contains(QStringLiteral("[fosd.storage]")));

    control.shutdown();
    const int before = g_spyCount.load();
    qInfo() << "RESTORED_HANDLER_MESSAGE";
    QVERIFY(g_spyCount.load() > before);
    QVERIFY(g_spyMessage.contains(QStringLiteral("RESTORED_HANDLER_MESSAGE")));
    qInstallMessageHandler(nullptr);
}

void LoggingTests::testSizeAndDailyRotationWithRetention()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    LoggingSettings settings;
    settings.directory = temporary.path();
    settings.maxFiles = 3;
    settings.retentionDays = 7;

    RotatingFileSink sink(settings);
    QDateTime clock(QDate(2026, 12, 1), QTime(12, 0));
    sink.setClock([&clock] { return clock; });
    sink.setMaxFileSizeBytes(512);
    QVERIFY(sink.open());

    for (int i = 0; i < 100; ++i)
        sink.write(QStringLiteral("rotation-line-%1-%2").arg(i).arg(QString(40, QLatin1Char('x'))));
    sink.flush();

    QVERIFY(QFile::exists(temporary.filePath(QStringLiteral("fosd-20261201.log"))));
    QVERIFY(QFile::exists(temporary.filePath(QStringLiteral("fosd-20261201.1.log"))));
    QVERIFY(QFile::exists(temporary.filePath(QStringLiteral("fosd-20261201.2.log"))));
    QCOMPARE(QDir(temporary.path()).entryList({QStringLiteral("fosd-*.log")}, QDir::Files).size(),
             3);

    clock = QDateTime(QDate(2026, 12, 2), QTime(0, 5));
    sink.write(QStringLiteral("midnight-rollover"));
    sink.flush();
    QVERIFY(QFile::exists(temporary.filePath(QStringLiteral("fosd-20261202.log"))));

    clock = QDateTime(QDate(2026, 12, 20), QTime(12, 0));
    sink.write(QStringLiteral("retention-rollover"));
    sink.flush();
    QVERIFY(QFile::exists(temporary.filePath(QStringLiteral("fosd-20261220.log"))));
    QVERIFY(!QFile::exists(temporary.filePath(QStringLiteral("fosd-20261201.log"))));
    QVERIFY(!QFile::exists(temporary.filePath(QStringLiteral("fosd-20261202.log"))));
}

void LoggingTests::testMultithreadedConcurrencyAndBackpressure()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    LoggingSettings settings;
    settings.directory = temporary.path();
    settings.minLevel = LogLevel::Debug;

    AsyncLogDispatcher dispatcher(settings);
    dispatcher.setMaxQueueSize(16);
    dispatcher.start();

    std::vector<std::thread> workers;
    workers.reserve(8);
    for (int threadIndex = 0; threadIndex < 8; ++threadIndex) {
        workers.emplace_back([&dispatcher, threadIndex] {
            const QMessageLogContext context("logging_tests.cpp", threadIndex, "worker",
                                             "fosd.test");
            for (int i = 0; i < 400; ++i)
                dispatcher.enqueue(QtInfoMsg, context,
                                   QStringLiteral("INFO_T%1_%2").arg(threadIndex).arg(i));
            for (int i = 0; i < 5; ++i)
                dispatcher.enqueue(QtWarningMsg, context,
                                   QStringLiteral("WARN_T%1_%2").arg(threadIndex).arg(i));
            for (int i = 0; i < 2; ++i)
                dispatcher.enqueue(QtCriticalMsg, context,
                                   QStringLiteral("CRIT_T%1_%2").arg(threadIndex).arg(i));
        });
    }
    for (std::thread &worker : workers)
        worker.join();

    dispatcher.flush();
    dispatcher.stop();

    AsyncLogDispatcher overflow(settings);
    overflow.setMaxQueueSize(0);
    overflow.start();
    overflow.enqueue(QtInfoMsg, QMessageLogContext("logging_tests.cpp", 1, "overflow",
                                                   "fosd.test"),
                     QStringLiteral("overflow-info"));
    overflow.flush();
    QVERIFY(overflow.droppedCount() > 0);
    overflow.stop();

    const QString text = readLogFiles(temporary.path());
    for (int threadIndex = 0; threadIndex < 8; ++threadIndex) {
        for (int i = 0; i < 5; ++i)
            QVERIFY(text.contains(QStringLiteral("WARN_T%1_%2").arg(threadIndex).arg(i)));
        for (int i = 0; i < 2; ++i)
            QVERIFY(text.contains(QStringLiteral("CRIT_T%1_%2").arg(threadIndex).arg(i)));
    }
}

void LoggingTests::testThrottledMacro()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    LoggingSettings settings;
    settings.directory = temporary.path();
    settings.minLevel = LogLevel::Info;
    LoggingControl &control = LoggingControl::instance();
    QVERIFY(control.initialize(settings));

    const auto throttled = [] {
        FOSD_LOG_WARN_THROTTLED(fosdComm, 60,
                                QStringLiteral("THROTTLE_TEST_MSG"));
    };
    for (int i = 0; i < 200; ++i)
        throttled();
    QThread::msleep(80);
    throttled();
    control.flush();

    const QString text = readLogFiles(temporary.path());
    QCOMPARE(text.count(QStringLiteral("THROTTLE_TEST_MSG")), 2);
    QVERIFY(text.count(QStringLiteral("[WARNING]")) >= 2);
    QVERIFY(text.contains(QStringLiteral("suppressed 199")) ||
            text.contains(QStringLiteral("suppressed")));
    control.shutdown();
}

void LoggingTests::testSanitizerComprehensive()
{
    SanitizationSummary summary;
    LogSanitizer sanitizer(QStringLiteral("C:/FOSD/App"),
                           QStringLiteral("D:/Models/Private"));

    const QString text = sanitizer.sanitizeText(
        QStringLiteral("C:/Users/\u5F20\u4E09/Desktop/secret.stl C:/FOSD/App/run "
                       "D:/Models/Private/model.stl 192.168.1.50 127.0.0.1 0.0.0.0"),
        &summary);
    QVERIFY(!text.contains(QStringLiteral("\u5F20\u4E09")));
    QVERIFY(!text.contains(QStringLiteral("192.168.1.50")));
    QVERIFY(text.contains(QStringLiteral("127.0.0.1")));
    QVERIFY(text.contains(QStringLiteral("0.0.0.0")));
    QVERIFY(text.contains(QStringLiteral("<REDACTED_IP>")));
    QVERIFY(summary.redactedPathCount > 0);
    QVERIFY(summary.redactedIpCount > 0);

    const QString ini = sanitizer.sanitizeIni(
        QStringLiteral("[storage.interrogator]\n"
                       "path=D:/PrivateData/run1\n"
                       "[calculation.models]\n"
                       "hyyIfe=D:/SecretModels/LeftWing2_new.stl\n"
                       "custom=D:/SecretModels/classified_wing.stl\n"
                       "[calculation]\n"
                       "strainCalibration.originalWavelength=1530.1, 1531.2, 1532.3\n"
                       "channelCalibration.calibrationFactors=@Invalid()\n"
                       "channelCalibration.calibrationOffsets=1,2"),
        &summary);
    QVERIFY(!ini.contains(QStringLiteral("PrivateData")));
    QVERIFY(!ini.contains(QStringLiteral("classified_wing")));
    QVERIFY(!ini.contains(QStringLiteral("1530.1")));
    QVERIFY(ini.contains(QStringLiteral("LeftWing2_new.stl")));
    QVERIFY(ini.contains(QStringLiteral("<REDACTED_ARRAY:len=3>")));
    QVERIFY(ini.contains(QStringLiteral("@Invalid()")));
    QVERIFY(summary.redactedCalibrationArrayCount > 0);
}

void LoggingTests::testDiagnosticZipIntegrityAndExclusion()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QVERIFY(QDir().mkpath(temporary.filePath(QStringLiteral("logs"))));
    QVERIFY(QDir().mkpath(temporary.filePath(QStringLiteral("CrashDumps"))));
    QVERIFY(QDir().mkpath(temporary.filePath(QStringLiteral("config"))));
    QVERIFY(QDir().mkpath(temporary.filePath(QStringLiteral("data/Model"))));

    QFile log(temporary.filePath(QStringLiteral("logs/run.log")));
    QVERIFY(log.open(QIODevice::WriteOnly));
    log.write("C:/Users/secret 192.168.1.50\n");
    log.close();
    QFile dump(temporary.filePath(QStringLiteral("CrashDumps/crash.dmp")));
    QVERIFY(dump.open(QIODevice::WriteOnly));
    dump.write("MDMP-test-dump");
    dump.close();
    QFile crash(temporary.filePath(QStringLiteral("CrashDumps/crash.crash.txt")));
    QVERIFY(crash.open(QIODevice::WriteOnly));
    crash.write("exception=0xC0000005 C:/Users/secret\n");
    crash.close();
    QFile config(temporary.filePath(QStringLiteral("config/parameters.ini")));
    QVERIFY(config.open(QIODevice::WriteOnly));
    config.write("[storage.interrogator]\npath=D:/PrivateData/run1\n"
                 "[calculation]\ncalibrationFactors=1,2,3\n");
    config.close();
    QFile decoy(temporary.filePath(QStringLiteral("logs/secret.csv")));
    QVERIFY(decoy.open(QIODevice::WriteOnly));
    decoy.write("must-not-be-included");
    decoy.close();
    QFile model(temporary.filePath(QStringLiteral("data/Model/secret.stl")));
    QVERIFY(model.open(QIODevice::WriteOnly));
    model.write("must-not-be-included");
    model.close();

    DiagnosticExportOptions options;
    options.outputPath = temporary.filePath(QStringLiteral("diagnostics.zip"));
    options.logDir = temporary.filePath(QStringLiteral("logs"));
    options.crashDumpDir = temporary.filePath(QStringLiteral("CrashDumps"));
    options.parametersIniPath = temporary.filePath(QStringLiteral("config/parameters.ini"));
    options.appDir = temporary.path();
    options.includeCrashDumps = true;
    options.includeSanitizedConfig = true;
    const DiagnosticExportResult result = DiagnosticBundler::createBundle(options);
    QVERIFY(result.ok);
    QVERIFY(result.sanitization.redactedPathCount > 0);
    QVERIFY(result.sanitization.redactedIpCount > 0);
    QVERIFY(QFileInfo(result.outputZipPath).size() > 64);

    const QString extracted = temporary.filePath(QStringLiteral("extracted"));
    const QString command = QStringLiteral(
        "Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                                .arg(result.outputZipPath, extracted);
    QProcess powershell;
    powershell.start(QStringLiteral("powershell.exe"),
                     {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), command});
    QVERIFY(powershell.waitForFinished(15000));
    QCOMPARE(powershell.exitCode(), 0);

    QVERIFY(QFileInfo::exists(QDir(extracted).filePath(QStringLiteral("system-info.json"))));
    QVERIFY(QFileInfo::exists(QDir(extracted).filePath(QStringLiteral("logs/run.log"))));
    QVERIFY(QFileInfo::exists(QDir(extracted).filePath(
        QStringLiteral("config/parameters.sanitized.ini"))));
    QVERIFY(QFileInfo::exists(QDir(extracted).filePath(QStringLiteral("crashes/crash.dmp"))));
    QVERIFY(QFileInfo::exists(
        QDir(extracted).filePath(QStringLiteral("crashes/crash.crash.txt"))));
    QVERIFY(QFileInfo::exists(QDir(extracted).filePath(QStringLiteral("diagnostics-manifest.json"))));

    QFile manifestFile(QDir(extracted).filePath(QStringLiteral("diagnostics-manifest.json")));
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    const QJsonObject manifest =
        QJsonDocument::fromJson(manifestFile.readAll()).object();
    const QJsonArray entries = manifest.value(QStringLiteral("files")).toArray();
    QVERIFY(!entries.isEmpty());
    for (const QJsonValue &entry : entries) {
        const QJsonObject item = entry.toObject();
        const QString relativePath = item.value(QStringLiteral("path")).toString();
        QFile extractedFile(QDir(extracted).filePath(relativePath));
        QVERIFY(extractedFile.open(QIODevice::ReadOnly));
        const QByteArray digest = QCryptographicHash::hash(extractedFile.readAll(),
                                                           QCryptographicHash::Sha256)
                                      .toHex();
        QCOMPARE(QString::fromLatin1(digest), item.value(QStringLiteral("sha256")).toString());
    }

    QDirIterator files(extracted, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        QVERIFY(!path.endsWith(QStringLiteral(".stl"), Qt::CaseInsensitive));
        QVERIFY(!path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive));
        QVERIFY(!path.endsWith(QStringLiteral(".sqlite"), Qt::CaseInsensitive));
    }

    const QString extractedLog = QDir(extracted).filePath(QStringLiteral("logs/run.log"));
    QFile sanitizedLog(extractedLog);
    QVERIFY(sanitizedLog.open(QIODevice::ReadOnly));
    const QString sanitized = QString::fromUtf8(sanitizedLog.readAll());
    QVERIFY(!sanitized.contains(QStringLiteral("192.168.1.50")));
    QVERIFY(!sanitized.contains(QStringLiteral("C:/Users/secret")));

    QFile sanitizedConfig(
        QDir(extracted).filePath(QStringLiteral("config/parameters.sanitized.ini")));
    QVERIFY(sanitizedConfig.open(QIODevice::ReadOnly));
    const QString configText = QString::fromUtf8(sanitizedConfig.readAll());
    QVERIFY(!configText.contains(QStringLiteral("PrivateData")));
}

QTEST_MAIN(LoggingTests)
#include "logging_tests.moc"
