#pragma once

#include "interfaces/LoggingTypes.h"
#include "core/AsyncLogDispatcher.h"
#include "crash/CrashHandlerWin.h"
#include <memory>
#include <mutex>

namespace fosd::logging {

class LoggingControl {
public:
    static LoggingControl &instance();
    static void emergencyFlushActiveLog() noexcept;

    bool initialize(const LoggingSettings &settings, const QString &appVersion = {},
                    const QString &appDir = {});
    void shutdown();
    void applySettings(const LoggingSettings &settings);
    LoggingSettings settings() const;
    void flush();
    void flushNativeHandle();
    quint64 droppedCount() const;
    QString logDirectory() const;
    QString crashDumpDirectory() const;
    bool hasPendingCrashMarker() const;
    QString readPendingCrashSummary() const;
    void clearPendingCrashMarker();
    DiagnosticExportResult exportDiagnostics(const DiagnosticExportOptions &in);

private:
    LoggingControl() = default;
    ~LoggingControl();
    static void handler(QtMsgType type, const QMessageLogContext &context, const QString &message);
    std::shared_ptr<AsyncLogDispatcher> dispatcherSnapshot() const;
    void replaceDispatcher(const LoggingSettings &settings);
    QString markerPath() const;

    // Serialize lifecycle operations separately so draining a writer never holds the handler lock.
    mutable std::mutex m_lifecycleMutex;
    mutable std::mutex m_controlMutex;
    std::shared_ptr<AsyncLogDispatcher> m_dispatcher;
    LoggingSettings m_settings;
    QtMessageHandler m_previousHandler = nullptr;
    CrashHandlerWin m_crash;
    QString m_appVersion;
    QString m_appDir;
};

class SessionGuard {
public:
    explicit SessionGuard(const LoggingSettings &settings = {}, const QString &appVersion = {},
                          const QString &appDir = {}) {
        LoggingControl::instance().initialize(settings, appVersion, appDir);
    }

    ~SessionGuard() {
        LoggingControl::instance().shutdown();
    }

    SessionGuard(const SessionGuard &) = delete;
    SessionGuard &operator=(const SessionGuard &) = delete;
};

using LoggingGuard = SessionGuard;
} // namespace fosd::logging
