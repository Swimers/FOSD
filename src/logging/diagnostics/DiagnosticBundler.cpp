#include "DiagnosticBundler.h"

#include "LogSanitizer.h"
#include "SystemInfoCollector.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfoList>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVector>

namespace fosd::logging {
namespace {

quint32 crc32(const QByteArray &data)
{
    quint32 crc = ~0u;
    for (const uchar byte : data) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

void write16(QByteArray &output, quint16 value)
{
    output.append(char(value & 0xff));
    output.append(char((value >> 8) & 0xff));
}

void write32(QByteArray &output, quint32 value)
{
    for (int index = 0; index < 4; ++index)
        output.append(char((value >> (index * 8)) & 0xff));
}

struct Entry {
    QByteArray name;
    QByteArray data;
    quint32 checksum = 0;
    quint32 localHeaderOffset = 0;
};

} // namespace

DiagnosticExportResult DiagnosticBundler::createBundle(const DiagnosticExportOptions &options)
{
    DiagnosticExportResult result;
    QVector<Entry> entries;
    SanitizationSummary summary;
    const LogSanitizer sanitizer(options.appDir, {});

    const auto addEntry = [&entries](const QByteArray &name, const QByteArray &data) {
        entries.push_back({name, data, crc32(data), 0});
    };

    addEntry("system-info.json",
             QJsonDocument(SystemInfoCollector::collect(options.appDir, options.appVersion))
                 .toJson());

    if (options.includeLogs && !options.logDir.isEmpty()) {
        const QDir logDirectory(options.logDir);
        const QDateTime cutoff =
            QDateTime::currentDateTime().addDays(-qMax(1, options.maxLogDays));
        const QFileInfoList logFiles = logDirectory.entryInfoList(
            {QStringLiteral("*.log")}, QDir::Files, QDir::Time);
        qint64 totalLogBytes = 0;
        for (const QFileInfo &fileInfo : logFiles) {
            if (fileInfo.lastModified() < cutoff)
                continue;
            QFile file(fileInfo.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray sanitized =
                sanitizer.sanitizeText(QString::fromUtf8(file.readAll()), &summary).toUtf8();
            if (totalLogBytes + sanitized.size() > options.maxLogBytes)
                continue;
            addEntry("logs/" + fileInfo.fileName().toUtf8(), sanitized);
            totalLogBytes += sanitized.size();
        }
    }

    if (options.includeSanitizedConfig && !options.parametersIniPath.isEmpty()) {
        QFile file(options.parametersIniPath);
        if (file.open(QIODevice::ReadOnly)) {
            addEntry("config/parameters.sanitized.ini",
                     sanitizer.sanitizeIni(QString::fromUtf8(file.readAll()), &summary).toUtf8());
        }
    }

    if (options.includeCrashDumps && !options.crashDumpDir.isEmpty()) {
        const QDir crashDirectory(options.crashDumpDir);
        const QFileInfoList crashFiles = crashDirectory.entryInfoList(
            {QStringLiteral("*.dmp"), QStringLiteral("*.crash.txt")}, QDir::Files, QDir::Time);
        for (const QFileInfo &fileInfo : crashFiles) {
            QFile file(fileInfo.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            QByteArray data = file.readAll();
            if (fileInfo.fileName().endsWith(QStringLiteral(".crash.txt")))
                data = sanitizer.sanitizeText(QString::fromUtf8(data), &summary).toUtf8();
            addEntry("crashes/" + fileInfo.fileName().toUtf8(), data);
        }
    }

    QJsonArray manifestFiles;
    for (const Entry &entry : entries) {
        manifestFiles.append(QJsonObject{
            {QStringLiteral("path"), QString::fromUtf8(entry.name)},
            {QStringLiteral("sizeBytes"), entry.data.size()},
            {QStringLiteral("sha256"), QString::fromLatin1(
                                           QCryptographicHash::hash(entry.data,
                                                                    QCryptographicHash::Sha256)
                                               .toHex())}});
    }
    const QJsonObject manifest{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("createdAtUtc"),
         QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {QStringLiteral("appVersion"), options.appVersion},
        {QStringLiteral("sanitizationSummary"),
         QJsonObject{{QStringLiteral("redactedPathCount"), summary.redactedPathCount},
                     {QStringLiteral("redactedIpCount"), summary.redactedIpCount},
                     {QStringLiteral("redactedCalibrationArrayCount"),
                      summary.redactedCalibrationArrayCount}}},
        {QStringLiteral("files"), manifestFiles}};
    addEntry("diagnostics-manifest.json", QJsonDocument(manifest).toJson());

    QByteArray archive;
    for (Entry &entry : entries) {
        entry.localHeaderOffset = archive.size();
        archive.append("PK\x03\x04");
        write16(archive, 20);
        write16(archive, 0x0800);
        write16(archive, 0);
        write16(archive, 0);
        write16(archive, 0);
        write32(archive, entry.checksum);
        write32(archive, entry.data.size());
        write32(archive, entry.data.size());
        write16(archive, entry.name.size());
        write16(archive, 0);
        archive += entry.name;
        archive += entry.data;
    }

    const quint32 centralDirectoryOffset = archive.size();
    for (const Entry &entry : entries) {
        archive.append("PK\x01\x02");
        write16(archive, 20);
        write16(archive, 20);
        write16(archive, 0x0800);
        write16(archive, 0);
        write16(archive, 0);
        write16(archive, 0);
        write32(archive, entry.checksum);
        write32(archive, entry.data.size());
        write32(archive, entry.data.size());
        write16(archive, entry.name.size());
        write16(archive, 0);
        write16(archive, 0);
        write16(archive, 0);
        write16(archive, 0);
        write32(archive, 0);
        write32(archive, entry.localHeaderOffset);
        archive += entry.name;
    }

    const quint32 centralDirectorySize = archive.size() - centralDirectoryOffset;
    archive.append("PK\x05\x06");
    write16(archive, 0);
    write16(archive, 0);
    write16(archive, entries.size());
    write16(archive, entries.size());
    write32(archive, centralDirectorySize);
    write32(archive, centralDirectoryOffset);
    write16(archive, 0);

    const QString outputPath = options.outputPath.isEmpty()
                                   ? QDir::temp().filePath(QStringLiteral("fosd-diagnostics.zip"))
                                   : options.outputPath;
    QFile output(outputPath);
    if (!output.open(QIODevice::WriteOnly)) {
        result.errorMessage = output.errorString();
        return result;
    }
    output.write(archive);
    result.ok = true;
    result.success = true;
    result.outputZipPath = output.fileName();
    result.archivePath = result.outputZipPath;
    result.filesIncluded = entries.size();
    result.totalBytes = archive.size();
    result.sanitization = summary;
    return result;
}

} // namespace fosd::logging