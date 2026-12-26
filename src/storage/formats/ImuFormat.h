#pragma once

#include "core/Datamodel/ImuFrame.h"
#include "storage/interfaces/StorageTypes.h"
#include <QDateTime>

namespace fosd {
namespace storage {

constexpr const char *ImuSchemaId = "fosd.imu.v2";

StorageTableSchema buildImuSchema(const QString &sessionId, const QDateTime &startUtc,
                                  const ImuStorageConfig &config, quint8 address);

bool formatImuRow(const core::ImuQuaternionSample &sample, ImuFields fields, StorageRecord *out,
                  QString *error);

} // namespace storage
} // namespace fosd
