#pragma once

#include "config/interfaces/CoreParameters.h"
#include "core/models/CalibratedData.h"
#include "core/models/CalculationResult.h"
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>

namespace fosd {
namespace storage {

struct StorageError {
    QString operation;
    QString message;
    QString path;
    quint64 sourceRevision = 0;
};

struct StorageColumn {
    QString name;
    QString sqlType;   // "TEXT", "INTEGER", "REAL"
    char format = 'g'; // printf-style float format for CSV ('f' or 'g')
    int precision = 0; // 0 = full double precision (max_digits10)
};

struct StorageTableSchema {
    QString schemaId;
    QString tableName;
    QVector<StorageColumn> columns;
    QVector<QPair<QString, QString>> meta;
};

struct StorageRecord {
    QVariantList values;
};

QStringList schemaColumnNames(const StorageTableSchema &schema);
bool validateRecords(const QVector<StorageRecord> &records, int expectedColumns, QString *error);
bool prepareOutputPath(const QString &path, QString *error);
QString formatReal(double value, char format, int precision);
QString deriveImuAddressPath(const QString &basePath, quint8 address);
QString formatImuAddressTag(quint8 address);
QString formatImuTableName(quint8 address);
qint64 fileSizeWithWal(const QString &path);

} // namespace storage
} // namespace fosd

Q_DECLARE_METATYPE(fosd::storage::InterrogatorStorageConfig)
Q_DECLARE_METATYPE(fosd::storage::ImuStorageConfig)
Q_DECLARE_METATYPE(fosd::storage::StorageError)
