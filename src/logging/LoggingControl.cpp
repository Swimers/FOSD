#include "LoggingControl.h"
#include "diagnostics/DiagnosticBundler.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QScopedValueRollback>
#include <atomic>
#include <thread>
#include <utility>

namespace fosd::logging {
namespace {
// The exception filter cannot acquire the control mutex or manipulate a shared_ptr.
// Pin the raw pointer during the native flush and retire it on the normal lifecycle thread.
std::atomic<AsyncLogDispatcher *> activeDispatcher{nullptr};
std::atomic<unsigned> emergencyReaders{0};
static_assert(decltype(activeDispatcher)::is_always_lock_free);
static_assert(decltype(emergencyReaders)::is_always_lock_free);

void retireDispatcher(const std::shared_ptr<AsyncLogDispatcher> &previous) {
    if (!previous)
        return;
    while (emergencyReaders.load() != 0)
        std::this_thread::yield();
    previous->stop();
}

QString defaultDirectory(const char *variable, const QString &appDir, const QString &folder) {
    const QString overridePath = qEnvironmentVariable(variable);
    if (!overridePath.isEmpty())
        return overridePath;
    return QDir(appDir.isEmpty() ? QCoreApplication::applicationDirPath() : appDir)
        .filePath(folder);
}
} // namespace

LoggingControl &LoggingControl::instance() {
    static LoggingControl control;
    return control;
}

LoggingControl::~LoggingControl() {
    shutdown();
}

bool LoggingControl::initialize(const LoggingSettings &settings, const QString &appVersion,
                                const QString &appDir) {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    const bool firstInstall = !dispatcherSnapshot();
    m_appVersion = appVersion.isEmpty() ? QCoreApplication::applicationVersion() : appVersion;
    m_appDir = appDir.isEmpty() ? QCoreApplication::applicationDirPath() : appDir;
    replaceDispatcher(settings);
    if (firstInstall)
        m_previousHandler = qInstallMessageHandler(handler);
    return true;
}

void LoggingControl::applySettings(const LoggingSettings &settings) {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    if (dispatcherSnapshot()) {
        replaceDispatcher(settings);
    } else {
        // Editing settings outside a logging session must not take over Qt's handler.
        QLoggingCategory::setFilterRules(settings.categoryRules);
        std::lock_guard<std::mutex> lock(m_controlMutex);
        m_settings = settings;
    }
}

void LoggingControl::replaceDispatcher(const LoggingSettings &settings) {
    LoggingSettings resolved = settings;
    if (resolved.directory.isEmpty())
        resolved.directory = defaultDirectory("FOSD_LOG_DIR", m_appDir, QStringLiteral("logs"));

    auto next = std::make_shared<AsyncLogDispatcher>(resolved);
    next->start();
    QLoggingCategory::setFilterRules(settings.categoryRules);

    std::shared_ptr<AsyncLogDispatcher> previous;
    {
        std::lock_guard<std::mutex> lock(m_controlMutex);
        m_settings = settings;
        previous = std::exchange(m_dispatcher, next);
        activeDispatcher.store(next.get());
    }
    retireDispatcher(previous);
    m_crash.shutdown();
    if (settings.enableCrashDump)
        m_crash.initialize(m_appVersion, settings, &LoggingControl::emergencyFlushActiveLog);
}

void LoggingControl::shutdown() {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    std::shared_ptr<AsyncLogDispatcher> previous;
    {
        std::lock_guard<std::mutex> lock(m_controlMutex);
        if (!m_dispatcher)
            return;
        qInstallMessageHandler(m_previousHandler);
        m_previousHandler = nullptr;
        previous = std::move(m_dispatcher);
        activeDispatcher.store(nullptr);
    }
    m_crash.shutdown();
    retireDispatcher(previous);
    if (!m_settings.categoryRules.isEmpty())
        QLoggingCategory::setFilterRules({});
}

std::shared_ptr<AsyncLogDispatcher> LoggingControl::dispatcherSnapshot() const {
    std::lock_guard<std::mutex> lock(m_controlMutex);
    return m_dispatcher;
}

LoggingSettings LoggingControl::settings() const {
    std::lock_guard<std::mutex> lock(m_controlMutex);
    return m_settings;
}

void LoggingControl::flush() {
    if (auto dispatcher = dispatcherSnapshot())
        dispatcher->flush();
}

quint64 LoggingControl::droppedCount() const {
    const auto dispatcher = dispatcherSnapshot();
    return dispatcher ? dispatcher->droppedCount() : 0;
}

QString LoggingControl::logDirectory() const {
    if (const auto dispatcher = dispatcherSnapshot())
        return dispatcher->directory();
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    return m_settings.directory.isEmpty()
               ? defaultDirectory("FOSD_LOG_DIR", m_appDir, QStringLiteral("logs"))
               : m_settings.directory;
}

QString LoggingControl::crashDumpDirectory() const {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    if (m_settings.enableCrashDump && !m_crash.dumpDirectory().isEmpty())
        return QDir::fromNativeSeparators(m_crash.dumpDirectory());
    return defaultDirectory("FOSD_CRASH_DUMP_DIR", m_appDir, QStringLiteral("CrashDumps"));
}

QString LoggingControl::markerPath() const {
    return QDir(crashDumpDirectory()).filePath(QStringLiteral("last_crash.marker"));
}

bool LoggingControl::hasPendingCrashMarker() const {
    return QFile::exists(markerPath());
}

QString LoggingControl::readPendingCrashSummary() const {
    QFile marker(markerPath());
    return marker.open(QIODevice::ReadOnly) ? QString::fromUtf8(marker.read(4096)) : QString();
}

void LoggingControl::clearPendingCrashMarker() {
    QFile::remove(markerPath());
}

DiagnosticExportResult LoggingControl::exportDiagnostics(const DiagnosticExportOptions &in) {
    flush();
    auto options = in;
    if (options.logDir.isEmpty())
        options.logDir = logDirectory();
    if (options.crashDumpDir.isEmpty())
        options.crashDumpDir = crashDumpDirectory();
    {
        std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
        if (options.appDir.isEmpty())
            options.appDir = m_appDir.isEmpty() ? QCoreApplication::applicationDirPath() : m_appDir;
        if (options.appVersion.isEmpty())
            options.appVersion =
                m_appVersion.isEmpty() ? QCoreApplication::applicationVersion() : m_appVersion;
    }
    if (options.parametersIniPath.isEmpty())
        options.parametersIniPath = defaultDirectory("FOSD_CONFIG_FILE", options.appDir,
                                                     QStringLiteral("config/parameters.ini"));
    return DiagnosticBundler::createBundle(options);
}

void LoggingControl::handler(QtMsgType type, const QMessageLogContext &context,
                             const QString &message) {
    static thread_local bool s_inHandler = false;
    if (s_inHandler)
        return;
    QScopedValueRollback<bool> guard(s_inHandler, true);
    auto &control = instance();
    std::shared_ptr<AsyncLogDispatcher> dispatcher;
    {
        // Complete admission before a concurrent swap can stop this dispatcher's worker.
        std::lock_guard<std::mutex> lock(control.m_controlMutex);
        dispatcher = control.m_dispatcher;
        if (dispatcher)
            dispatcher->enqueue(type, context, message);
    }
    if (dispatcher && type == QtFatalMsg)
        dispatcher->flush();
}

void LoggingControl::flushNativeHandle() {
    emergencyFlushActiveLog();
}

void LoggingControl::emergencyFlushActiveLog() noexcept {
    emergencyReaders.fetch_add(1);
    if (auto *dispatcher = activeDispatcher.load())
        dispatcher->flushNativeHandle();
    emergencyReaders.fetch_sub(1);
}
} // namespace fosd::logging
