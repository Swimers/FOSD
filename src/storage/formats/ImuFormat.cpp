#include "storage/formats/ImuFormat.h"
#include <algorithm>
#include <cmath>

namespace fosd {
namespace storage {

StorageTableSchema buildImuSchema(const QString &sessionId, const QDateTime &startUtc,
                                  const ImuStorageConfig &config, quint8 address) {
    StorageTableSchema schema;
    schema.schemaId = QString::fromLatin1(ImuSchemaId);
    schema.tableName = formatImuTableName(address);

    const bool full = (config.precision == PrecisionMode::Full);

    // Timestamp (UTC ISO 8601 with ms) is always mandatory.
    schema.columns.append({QStringLiteral("ts_utc"), QStringLiteral("TEXT"), 'g', 0});

    if (config.fields.testFlag(ImuField::Address))
        schema.columns.append({QStringLiteral("address"), QStringLiteral("TEXT"), 'g', 0});

    if (config.fields.testFlag(ImuField::Quaternion)) {
        const char fmt = full ? 'g' : 'f';
        const int prec = full ? 0 : 6;
        schema.columns.append({QStringLiteral("qw"), QStringLiteral("REAL"), fmt, prec});
        schema.columns.append({QStringLiteral("qx"), QStringLiteral("REAL"), fmt, prec});
        schema.columns.append({QStringLiteral("qy"), QStringLiteral("REAL"), fmt, prec});
        schema.columns.append({QStringLiteral("qz"), QStringLiteral("REAL"), fmt, prec});
    }

    schema.meta.append({QStringLiteral("session_id"), sessionId});
    schema.meta.append(
        {QStringLiteral("start_utc"), startUtc.toUTC().toString(Qt::ISODateWithMs)});
    schema.meta.append({QStringLiteral("fields"), QString::number(int(config.fields))});
    schema.meta.append(
        {QStringLiteral("precision"), full ? QStringLiteral("full") : QStringLiteral("compact")});
    if (!config.fields.testFlag(ImuField::Address))
        schema.meta.append({QStringLiteral("address"), formatImuAddressTag(address)});
    return schema;
}

bool formatImuRow(const core::ImuQuaternionSample &sample, ImuFields fields, StorageRecord *out,
                  QString *error) {
    if (error)
        error->clear();
    if (!out)
        return false;
    if (!sample.receivedAtUtc.isValid()) {
        if (error)
            *error = QStringLiteral("IMU sample has an invalid timestamp");
        return false;
    }

    StorageRecord row;
    row.values.append(sample.receivedAtUtc.toUTC().toString(Qt::ISODateWithMs));

    if (fields.testFlag(ImuField::Address))
        row.values.append(formatImuAddressTag(sample.address));

    if (fields.testFlag(ImuField::Quaternion)) {
        const auto &q = sample.quaternionWxyz;
        if (!std::all_of(q.begin(), q.end(), [](double v) { return std::isfinite(v); }) ||
            std::all_of(q.begin(), q.end(), [](double v) { return v == 0.0; })) {
            if (error)
                *error = QStringLiteral("Invalid IMU quaternion for address %1")
                             .arg(formatImuAddressTag(sample.address));
            return false;
        }
        for (double component : q)
            row.values.append(component);
    }

    *out = std::move(row);
    return true;
}

} // namespace storage
} // namespace fosd
