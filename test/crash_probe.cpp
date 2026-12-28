#include "logging/LoggingControl.h"
#include <QCoreApplication>
#include <QLoggingCategory>
#include <cstdlib>
#include <exception>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
int main(int argc, char **argv) { QCoreApplication app(argc, argv); app.setApplicationVersion(QStringLiteral("4.1.0-test")); fosd::logging::LoggingSettings s; for(int i=1;i<argc;++i){ const QString a=QString::fromLocal8Bit(argv[i]); if(a.startsWith("--max-dumps=")) s.maxCrashDumps=a.mid(12).toInt(); } s.enableCrashDump=true; s.directory=qEnvironmentVariable("FOSD_LOG_DIR"); fosd::logging::SessionGuard guard(s); qInfo() << "PRE_CRASH_MARKER_LINE"; fosd::logging::LoggingControl::instance().flush(); qInfo() << "UNFLUSHED_MARKER"; const QString mode = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString(); if(mode==QStringLiteral("--mode=none")) return 0; if (mode.contains("access_violation")) {
#ifdef Q_OS_WIN
    RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
    volatile int *p=nullptr; *p=42;
#endif
 } if (mode.contains("terminate")) std::terminate(); return 0; }
