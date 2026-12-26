#include "storage/interfaces/StorageTypes.h"
#include <QDir>
#include <QFileInfo>
#include <cmath>
#include <limits>

namespace fosd {
namespace storage {

QStringList schemaColumnNames(const StorageTableSchema &schema) {
    QStringList names;
    names.reserve(schema.columns.size());
    for (const auto &col : schema.columns)
        names.append(col.name);
    return names;
}

bool validateRecords(const QVector<StorageRecord> &records, int expectedColumns, QString *error) {
    if (error)
        error->clear();
    if (expectedColumns <= 0) {
        if (error)
            *error = QStringLiteral("Storage schema has no columns");
        return false;
    }
    for (const auto &record : records) {
        if (record.values.size() != expectedColumns) {
            if (error)
                *error = QStringLiteral("Storage record column count (%1) does not match schema (%2)")
                             .arg(record.values.size())
                             .arg(expectedColumns);
            return false;
        }
    }
    return true;
}

bool prepareOutputPath(const QString &path, QString *error) {
    const QFileInfo info(path);
    if (path.trimmed().isEmpty() || info.isDir() || !QDir().mkpath(info.absolutePath())) {
        if (error)
            *error = QStringLiteral("Cannot create storage directory or invalid file path: %1")
                         .arg(path);
        return false;
    }
    return true;
}

QString formatReal(double value, char format, int precision) {
    if (std::isnan(value))
        return QStringLiteral("NaN");
    if (!std::isfinite(value))
        return value > 0.0 ? QStringLiteral("Inf") : QStringLiteral("-Inf");
    const int digits = precision > 0 ? precision : std::numeric_limits<double>::max_digits10;
    return QString::number(value, format, digits);
}

QString formatImuAddressTag(quint8 address) {
    return QStringLiteral("0x%1").arg(address, 2, 16, QLatin1Char('0'));
}

QString formatImuTableName(quint8 address) {
    return QStringLiteral("imu_0x%1").arg(address, 2, 16, QLatin1Char('0'));
}

QString deriveImuAddressPath(const QString &basePath, quint8 address) {
    const QFileInfo info(basePath);
    const QString tag = formatImuAddressTag(address);
    const QString dir = info.path();
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix();
    const QString ext = suffix.isEmpty() ? QStringLiteral("csv") : suffix;
    const QString fileName = QStringLiteral("%1_%2.%3").arg(base, tag, ext);
    if (dir.isEmpty() || dir == QStringLiteral("."))
        return fileName;
    return QDir(dir).filePath(fileName);
}

qint64 fileSizeWithWal(const QString &path) {
    if (path.isEmpty())
        return -1;
    const QFileInfo mainInfo(path);
    if (!mainInfo.isFile())
        return -1;
    qint64 total = mainInfo.size();
    const QFileInfo walInfo(path + QStringLiteral("-wal"));
    if (walInfo.isFile())
        total += walInfo.size();
    return total;
}

} // namespace storage
} // namespace fosd
