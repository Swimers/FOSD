#include "LogSanitizer.h"

#include <QRegularExpression>

namespace fosd::logging {
namespace {

void countPath(SanitizationSummary *summary)
{
    if (summary) {
        ++summary->redactedPathCount;
        ++summary->paths;
    }
}

void countIp(SanitizationSummary *summary)
{
    if (summary) {
        ++summary->redactedIpCount;
        ++summary->ips;
    }
}

void countArray(SanitizationSummary *summary)
{
    if (summary) {
        ++summary->redactedCalibrationArrayCount;
        ++summary->arrays;
    }
}

void replaceLiteralInsensitive(QString &text, const QString &needle,
                               const QString &replacement, SanitizationSummary *summary)
{
    if (needle.isEmpty())
        return;
    int offset = 0;
    while (true) {
        const int index = text.indexOf(needle, offset, Qt::CaseInsensitive);
        if (index < 0)
            break;
        text.replace(index, needle.size(), replacement);
        offset = index + replacement.size();
        countPath(summary);
    }
}

QString basename(const QString &value)
{
    return value.section(QRegularExpression(QStringLiteral("[/\\\\]")), -1);
}

} // namespace

LogSanitizer::LogSanitizer(const QString &appDir, const QString &modelRoot)
    : m_app(appDir)
    , m_model(modelRoot.isEmpty() ? qEnvironmentVariable("FOSD_MODEL_ROOT") : modelRoot)
    , m_user(qEnvironmentVariable("USERPROFILE"))
{
}

QString LogSanitizer::sanitizeText(const QString &input, SanitizationSummary *summary) const
{
    QString text = input;

    if (!m_user.isEmpty())
        replaceLiteralInsensitive(text, m_user, QStringLiteral("<USERPROFILE>"), summary);

    const QRegularExpression userPath(
        QStringLiteral("(?i)[A-Za-z]:[/\\\\]Users[/\\\\][^/\\\\\\s]+"),
        QRegularExpression::UseUnicodePropertiesOption);
    auto userMatches = userPath.globalMatch(text);
    QStringList users;
    while (userMatches.hasNext())
        users.push_back(userMatches.next().captured(0));
    for (const QString &match : users) {
        if (text.contains(match, Qt::CaseInsensitive)) {
            replaceLiteralInsensitive(text, match, QStringLiteral("<USERPROFILE>"), summary);
        }
    }

    if (!m_app.isEmpty())
        replaceLiteralInsensitive(text, m_app, QStringLiteral("<APP_DIR>"), summary);
    if (!m_model.isEmpty())
        replaceLiteralInsensitive(text, m_model, QStringLiteral("<MODEL_ROOT>"), summary);

    const QRegularExpression ipPattern(
        QStringLiteral("\\b(?!127\\.0\\.0\\.1\\b|0\\.0\\.0\\.0\\b)(?:\\d{1,3}\\.){3}\\d{1,3}\\b"));
    auto ipMatches = ipPattern.globalMatch(text);
    QStringList ips;
    while (ipMatches.hasNext())
        ips.push_back(ipMatches.next().captured(0));
    for (const QString &ip : ips) {
        text.replace(ip, QStringLiteral("<REDACTED_IP>"));
        countIp(summary);
    }

    const QRegularExpression pathPattern(QStringLiteral("[A-Za-z]:[/\\\\][^\\s\"'<>|]+"));
    auto pathMatches = pathPattern.globalMatch(text);
    QStringList paths;
    while (pathMatches.hasNext())
        paths.push_back(pathMatches.next().captured(0));
    for (const QString &path : paths) {
        const QString replacement = QStringLiteral("<REDACTED_PATH>/") + basename(path);
        text.replace(path, replacement);
        countPath(summary);
    }

    return text;
}

QString LogSanitizer::sanitizeIni(const QString &input, SanitizationSummary *summary) const
{
    static const QSet<QString> bundledModels = {
        QStringLiteral("LeftWing2_new.stl"),
        QStringLiteral("imu_flat_reference_800x400mm.stl"),
        QStringLiteral("imu_membrane_1000x1000mm.stl"),
        QStringLiteral("YZX5.stl")};

    QStringList output;
    QString section;
    for (const QString &line : input.split('\n')) {
        QString sanitizedLine = line;
        if (line.trimmed().startsWith('['))
            section = line.trimmed();

        const int equals = line.indexOf('=');
        if (equals > 0) {
            const QString key = line.left(equals).trimmed();
            QString value = line.mid(equals + 1).trimmed();

            if (key.compare(QStringLiteral("path"), Qt::CaseInsensitive) == 0 &&
                section.startsWith(QStringLiteral("[storage."), Qt::CaseInsensitive) &&
                !value.isEmpty()) {
                value = QStringLiteral("<REDACTED_PATH>");
                countPath(summary);
            } else if (section.compare(QStringLiteral("[calculation.models]"),
                                       Qt::CaseInsensitive) == 0) {
                const QString modelName = basename(value);
                if (bundledModels.contains(modelName)) {
                    value = QStringLiteral("data/Model/") + modelName;
                } else if (!value.isEmpty()) {
                    value = QStringLiteral("<REDACTED_PATH>");
                    countPath(summary);
                }
            } else if ((key.contains(QStringLiteral("originalWavelength"), Qt::CaseInsensitive) ||
                        key.contains(QStringLiteral("calibrationFactors"), Qt::CaseInsensitive) ||
                        key.contains(QStringLiteral("calibrationOffsets"), Qt::CaseInsensitive)) &&
                       !value.isEmpty() && value != QStringLiteral("@Invalid()")) {
                const int count = value.split(',', Qt::SkipEmptyParts).size();
                value = QStringLiteral("<REDACTED_ARRAY:len=%1>").arg(count);
                countArray(summary);
            }

            sanitizedLine = key + QLatin1Char('=') + sanitizeText(value, summary);
        } else {
            sanitizedLine = sanitizeText(line, summary);
        }
        output.push_back(sanitizedLine);
    }
    return output.join(QLatin1Char('\n'));
}

QString LogSanitizer::sanitizePath(const QString &path)
{
    return LogSanitizer().sanitizeText(path, nullptr);
}

SanitizationResult LogSanitizer::sanitize(const QString &input)
{
    SanitizationResult result;
    result.text = LogSanitizer().sanitizeText(input, nullptr);
    return result;
}

} // namespace fosd::logging
