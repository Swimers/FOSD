#pragma once

#include "storage/interfaces/StorageTypes.h"
#include <QDateTime>
#include <memory>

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

struct InterrogatorDofPayload {
    core::FrameSnapshotPtr sourceFrame;
    QString algorithmId;
    QVector<double> nodeDofs;
};
using InterrogatorDofPayloadPtr = std::shared_ptr<const InterrogatorDofPayload>;

InterrogatorDofPayloadPtr makeInterrogatorDofPayload(const core::CalculationResultPtr &result);

struct InterrogatorRowData {
    qint64 timestampMs = 0;
    core::FrameSnapshotPtr frame;
    core::CalibratedDataPtr calibrated;
    InterrogatorDofPayloadPtr dofPayload;

    core::FrameSnapshotPtr sourceFrame() const {
        if (frame)
            return frame;
        if (calibrated && calibrated->sourceFrame)
            return calibrated->sourceFrame;
        return dofPayload ? dofPayload->sourceFrame : nullptr;
    }
};

StorageTableSchema buildInterrogatorSchema(const QString &sessionId, const QDateTime &startUtc,
                                           const InterrogatorRowLayout &layout);

bool formatInterrogatorRow(const InterrogatorRowLayout &layout, const InterrogatorRowData &data,
                           StorageRecord *out, QString *error);

QString formatInterrogatorSource(const core::FrameSnapshotPtr &frame);

} // namespace storage
} // namespace fosd
