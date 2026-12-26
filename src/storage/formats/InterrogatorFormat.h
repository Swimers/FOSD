#pragma once

#include "storage/interfaces/StorageTypes.h"
#include <QDateTime>

namespace fosd {
namespace storage {

constexpr const char *InterrogatorSchemaId = "fosd.interrogator.v2";
constexpr const char *InterrogatorTableName = "interrogator_frames";

struct InterrogatorRowLayout {
    InterrogatorFields fields;
    PrecisionMode precision = PrecisionMode::Compact;
    int wavelengthCount = 0;
    int strainCount = 0;
    int dofCount = 0;
    QString algorithmId;
    QStringList wavelengthLabels;
};

struct InterrogatorRowData {
    qint64 timestampMs = 0;
    core::FrameSnapshotPtr frame;
    core::CalibratedDataPtr calibrated;
    core::CalculationResultPtr result;
};

StorageTableSchema buildInterrogatorSchema(const QString &sessionId, const QDateTime &startUtc,
                                           const InterrogatorRowLayout &layout);

bool formatInterrogatorRow(const InterrogatorRowLayout &layout, const InterrogatorRowData &data,
                           StorageRecord *out, QString *error);

QString formatInterrogatorSource(const core::FrameSnapshotPtr &frame);

} // namespace storage
} // namespace fosd
