#pragma once

#include <QString>
#include <QStringList>
#include <QHash>

namespace fosd::logging {

enum class LogLevel : int {
    Debug = 0,
    Info = 1,
    Warning = 2,
    Critical = 3,
    Fatal = 4
};

struct LoggingSettings {
    bool enabled = true;
    LogLevel minLevel = LogLevel::Info;
    int maxFileSizeMb = 10;
    int maxFiles = 10;
    int retentionDays = 14;
    bool enableCrashDump = true;
    int maxCrashDumps = 5;
    QString categoryRules;
    QString directory;
};

struct SanitizationSummary { int redactedPathCount=0; int redactedIpCount=0; int redactedCalibrationArrayCount=0; int paths=0; int iniPaths=0; int arrays=0; int ips=0; int total() const { return paths+iniPaths+arrays+ips; } };

struct DiagnosticExportOptions {
    QString outputPath;
    bool includeCrashDumps = false;
    bool includeLogs = true;
    bool includeConfig = true; QString logDir; QString crashDumpDir; QString parametersIniPath; QString appDir; QString appVersion; int maxLogDays=3; qint64 maxLogBytes=20*1024*1024; bool includeSanitizedConfig=true;
};

struct DiagnosticExportResult {
    bool success = false;
    bool ok = false; QString outputZipPath; QString errorMessage; qint64 totalBytes=0;
    QString archivePath;
    QString error;
    int filesIncluded = 0;
    int redactedValues = 0;
    SanitizationSummary sanitization;
};

} // namespace fosd::logging




