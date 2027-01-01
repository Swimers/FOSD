#include "storage/formats/InterrogatorFormat.h"
#include <QSet>
#include <cmath>

namespace fosd {
namespace storage {
namespace {

QString transportName(core::TransportKind transport) {
    switch (transport) {
        case core::TransportKind::Serial:
            return QStringLiteral("serial");
        case core::TransportKind::Udp:
            return QStringLiteral("udp");
        case core::TransportKind::Tcp:
            return QStringLiteral("tcp");
    }
    return QString();
}

} // namespace

InterrogatorDofPayloadPtr makeInterrogatorDofPayload(const core::CalculationResultPtr &result) {
    if (!result || !result->sourceFrame)
        return {};
    auto payload = std::make_shared<InterrogatorDofPayload>();
    payload->sourceFrame = result->sourceFrame;
    payload->algorithmId = result->algorithmId;
    payload->nodeDofs = result->nodeDofs;
    return payload;
}

QString formatInterrogatorSource(const core::FrameSnapshotPtr &frame) {
    if (!frame)
        return QString();
    const QString kind = transportName(frame->source.transport);
    if (frame->source.address.isEmpty() && frame->source.port == 0)
        return kind;
    if (frame->source.port == 0)
        return QStringLiteral("%1:%2").arg(kind, frame->source.address);
    return QStringLiteral("%1:%2:%3").arg(kind, frame->source.address).arg(frame->source.port);
}

StorageTableSchema buildInterrogatorSchema(const QString &sessionId, const QDateTime &startUtc,
                                           const InterrogatorRowLayout &layout) {
    StorageTableSchema schema;
    schema.schemaId = QString::fromLatin1(InterrogatorSchemaId);
    schema.tableName = QString::fromLatin1(InterrogatorTableName);

    const bool full = (layout.precision == PrecisionMode::Full);

    // Timestamp (relative ms from session start) is always mandatory.
    schema.columns.append({QStringLiteral("ts_ms"), QStringLiteral("INTEGER"), 'g', 0});

    if (layout.fields.testFlag(InterrogatorField::Source)) {
        schema.columns.append({QStringLiteral("source"), QStringLiteral("TEXT"), 'g', 0});
    }

    if (layout.fields.testFlag(InterrogatorField::Wavelength)) {
        QSet<QString> used;
        for (int i = 0; i < layout.wavelengthCount; ++i) {
            QString colName;
            if (i < layout.wavelengthLabels.size() && !layout.wavelengthLabels[i].isEmpty() &&
                !used.contains(layout.wavelengthLabels[i])) {
                colName = layout.wavelengthLabels[i];
                used.insert(colName);
            } else {
                colName = QStringLiteral("wl_%1").arg(i);
                used.insert(colName);
            }
            schema.columns.append(
                {colName, QStringLiteral("REAL"), full ? 'g' : 'f', full ? 0 : 4});
        }
    }

    if (layout.fields.testFlag(InterrogatorField::Strain)) {
        for (int i = 0; i < layout.strainCount; ++i) {
            schema.columns.append({QStringLiteral("eps_%1").arg(i), QStringLiteral("REAL"),
                                   full ? 'g' : 'f', full ? 0 : 2});
        }
    }

    if (layout.fields.testFlag(InterrogatorField::NodeDof)) {
        for (int i = 0; i < layout.dofCount; ++i) {
            schema.columns.append({QStringLiteral("dof_%1").arg(i), QStringLiteral("REAL"), 'g',
                                   full ? 0 : 6});
        }
    }

    schema.meta.append({QStringLiteral("session_id"), sessionId});
    schema.meta.append(
        {QStringLiteral("start_utc"), startUtc.toUTC().toString(Qt::ISODateWithMs)});
    schema.meta.append({QStringLiteral("fields"), QString::number(int(layout.fields))});
    schema.meta.append(
        {QStringLiteral("precision"), full ? QStringLiteral("full") : QStringLiteral("compact")});
    if (layout.fields.testFlag(InterrogatorField::Wavelength))
        schema.meta.append({QStringLiteral("wl_count"), QString::number(layout.wavelengthCount)});
    if (layout.fields.testFlag(InterrogatorField::Strain))
        schema.meta.append({QStringLiteral("eps_count"), QString::number(layout.strainCount)});
    if (layout.fields.testFlag(InterrogatorField::NodeDof)) {
        schema.meta.append({QStringLiteral("dof_count"), QString::number(layout.dofCount)});
        if (!layout.algorithmId.isEmpty())
            schema.meta.append({QStringLiteral("alg"), layout.algorithmId});
    }
    return schema;
}

bool formatInterrogatorRow(const InterrogatorRowLayout &layout, const InterrogatorRowData &data,
                           StorageRecord *out, QString *error) {
    if (error)
        error->clear();
    if (!out)
        return false;

    const auto srcFrame = data.sourceFrame();
    if (!srcFrame) {
        if (error)
            *error = QStringLiteral("Interrogator row has no source frame");
        return false;
    }

    StorageRecord row;
    row.values.append(QVariant::fromValue(qlonglong(data.timestampMs)));

    if (layout.fields.testFlag(InterrogatorField::Source))
        row.values.append(formatInterrogatorSource(srcFrame));

    if (layout.fields.testFlag(InterrogatorField::Wavelength)) {
        const auto wl = std::dynamic_pointer_cast<const core::WavelengthFrame>(srcFrame->data);
        if (wl) {
            if (wl->records.size() != layout.wavelengthCount) {
                if (error)
                    *error = QStringLiteral(
                                 "Wavelength channel count changed from %1 to %2 during recording")
                                 .arg(layout.wavelengthCount)
                                 .arg(wl->records.size());
                return false;
            }
            for (int i = 0; i < layout.wavelengthCount; ++i) {
                const double val = wl->records[i].wavelength;
                if (std::isfinite(val))
                    row.values.append(val);
                else if (std::isnan(val))
                    row.values.append(QStringLiteral("NaN"));
                else
                    row.values.append(val > 0.0 ? QStringLiteral("Inf") : QStringLiteral("-Inf"));
            }
        } else {
            for (int i = 0; i < layout.wavelengthCount; ++i)
                row.values.append(QVariant());
        }
    }

    if (layout.fields.testFlag(InterrogatorField::Strain)) {
        if (data.calibrated) {
            const auto &strains = !data.calibrated->selectedStrains.isEmpty()
                                      ? data.calibrated->selectedStrains
                                      : data.calibrated->calibratedStrains;
            if (strains.size() != layout.strainCount) {
                if (error)
                    *error =
                        QStringLiteral("Strain count changed from %1 to %2 during recording")
                            .arg(layout.strainCount)
                            .arg(strains.size());
                return false;
            }
            for (int i = 0; i < layout.strainCount; ++i) {
                const double val = strains[i];
                row.values.append(std::isfinite(val) ? QVariant(val) : QVariant());
            }
        } else {
            for (int i = 0; i < layout.strainCount; ++i)
                row.values.append(QVariant());
        }
    }

    if (layout.fields.testFlag(InterrogatorField::NodeDof)) {
        if (data.dofPayload) {
            if (data.dofPayload->nodeDofs.size() != layout.dofCount) {
                if (error)
                    *error = QStringLiteral("DOF count changed from %1 to %2 during recording")
                                 .arg(layout.dofCount)
                                 .arg(data.dofPayload->nodeDofs.size());
                return false;
            }
            for (int i = 0; i < layout.dofCount; ++i) {
                const double val = data.dofPayload->nodeDofs[i];
                row.values.append(std::isfinite(val) ? QVariant(val) : QVariant());
            }
        } else {
            for (int i = 0; i < layout.dofCount; ++i)
                row.values.append(QVariant());
        }
    }

    *out = std::move(row);
    return true;
}

} // namespace storage
} // namespace fosd
