#include "FOSD-Classic-QWidgets/model/WorkbenchModel.h"
#include <QFile>
#include <QHash>
#include <QSet>
#include <QtCore5Compat/QTextCodec>
#include <algorithm>
#include <cmath>
#include <limits>
namespace fosd {
namespace application {
using namespace visualization;
namespace {

QString decodeCsvText(const QByteArray &raw) {
    QByteArray bytes = raw;
    if (bytes.startsWith("\xEF\xBB\xBF")) {
        bytes.remove(0, 3);
        return QString::fromUtf8(bytes);
    }
    if (auto *utf8 = QTextCodec::codecForName("UTF-8")) {
        QTextCodec::ConverterState state;
        const QString text = utf8->toUnicode(bytes.constData(), bytes.size(), &state);
        if (state.invalidChars == 0)
            return text;
    }
    return QString::fromLocal8Bit(bytes);
}

bool splitCsvLine(const QString &line, QStringList &fields, QString *error) {
    fields.clear();
    QString current;
    bool inQuotes = false;
    bool fieldQuoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (inQuotes) {
            if (ch == QLatin1Char('"')) {
                if (i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                    current.append(QLatin1Char('"'));
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                current.append(ch);
            }
        } else if (ch == QLatin1Char('"') && current.trimmed().isEmpty()) {
            current.clear();
            inQuotes = true;
            fieldQuoted = true;
        } else if (ch == QLatin1Char(',')) {
            fields.append(fieldQuoted ? current : current.trimmed());
            current.clear();
            fieldQuoted = false;
        } else {
            current.append(ch);
        }
    }
    if (inQuotes) {
        if (error)
            *error = QObject::tr("引号未闭合");
        return false;
    }
    fields.append(fieldQuoted ? current : current.trimmed());
    return true;
}

QString normalizeHeaderKey(QString key) {
    key = key.trimmed().toLower();
    key.remove(QLatin1Char(' '));
    key.remove(QLatin1Char('\t'));
    key.remove(QLatin1Char('_'));
    key.remove(QLatin1Char('-'));
    key.remove(QStringLiteral("(mm)"));
    key.remove(QStringLiteral("（mm）"));
    key.remove(QStringLiteral("mm"));
    return key;
}

enum class CsvColumn {
    Id,
    Source,
    X,
    Y,
    Z,
    Label,
    Imu,
    CubeSide,
    MaxDistance
};

bool recognizeHeaderColumn(const QString &raw, CsvColumn *column) {
    const QString k = normalizeHeaderKey(raw);
    if (k == "id" || k == "pointid" || k == "nodeid" || k == QString::fromUtf8("编号") ||
        k == QString::fromUtf8("点编号") || k == QString::fromUtf8("节点编号") ||
        k == QString::fromUtf8("结点编号") || k == QString::fromUtf8("关键点编号")) {
        *column = CsvColumn::Id;
        return true;
    }
    if (k == "source" || k == "type" || k == "kind" || k == "mode" ||
        k == QString::fromUtf8("来源") || k == QString::fromUtf8("类型") ||
        k == QString::fromUtf8("模式")) {
        *column = CsvColumn::Source;
        return true;
    }
    if (k == "x" || k == "x0" || k == QString::fromUtf8("x坐标") ||
        k == QString::fromUtf8("原x坐标")) {
        *column = CsvColumn::X;
        return true;
    }
    if (k == "y" || k == "y0" || k == QString::fromUtf8("y坐标") ||
        k == QString::fromUtf8("原y坐标")) {
        *column = CsvColumn::Y;
        return true;
    }
    if (k == "z" || k == "z0" || k == QString::fromUtf8("z坐标") ||
        k == QString::fromUtf8("原z坐标")) {
        *column = CsvColumn::Z;
        return true;
    }
    if (k == "label" || k == "name" || k == "text" || k == QString::fromUtf8("名称") ||
        k == QString::fromUtf8("文本名称") || k == QString::fromUtf8("标签")) {
        *column = CsvColumn::Label;
        return true;
    }
    if (k == "imu" || k == "imuaddress" || k == "address" ||
        k == QString::fromUtf8("imu地址") || k == QString::fromUtf8("姿态来源")) {
        *column = CsvColumn::Imu;
        return true;
    }
    if (k == "cubeside" || k == "cubesidelength" || k == "side" || k == "size" ||
        k == QString::fromUtf8("边长") || k == QString::fromUtf8("方块边长")) {
        *column = CsvColumn::CubeSide;
        return true;
    }
    if (k == "maxdistance" || k == "tolerance" || k == "radius" ||
        k == QString::fromUtf8("拾取半径") || k == QString::fromUtf8("最大距离") ||
        k == QString::fromUtf8("容差")) {
        *column = CsvColumn::MaxDistance;
        return true;
    }
    return false;
}

bool parsePointIdText(const QString &text, vtkIdType *id) {
    bool ok = false;
    const auto value = text.trimmed().toLongLong(&ok);
    if (!ok || value < 0 || value > std::numeric_limits<vtkIdType>::max())
        return false;
    *id = vtkIdType(value);
    return true;
}

bool parseFiniteDouble(const QString &text, double *value) {
    bool ok = false;
    *value = text.trimmed().toDouble(&ok);
    return ok && std::isfinite(*value);
}

bool parseImuAddressText(const QString &raw, quint8 *address) {
    const QString text = raw.trimmed().toLower();
    if (text.isEmpty() || text == "0" || text == "-" || text == QString::fromUtf8("—") ||
        text == "none" || text == QString::fromUtf8("无") ||
        text == QString::fromUtf8("不绑定")) {
        *address = 0;
        return true;
    }
    bool ok = false;
    uint parsed = 0;
    if (text.startsWith(QStringLiteral("0x")))
        parsed = text.mid(2).toUInt(&ok, 16);
    else
        parsed = text.toUInt(&ok, 10);
    if (!ok || parsed < core::ImuFirstAddress || parsed > core::ImuLastAddress)
        return false;
    *address = quint8(parsed);
    return true;
}

enum class ImportRowMode { Auto, Model, Pick, External };

bool parseRowMode(const QString &raw, ImportRowMode *mode) {
    const QString text = raw.trimmed().toLower();
    if (text.isEmpty()) {
        *mode = ImportRowMode::Auto;
        return true;
    }
    if (text == "model" || text == "vertex" || text == "key" || text == "keypoint" ||
        text == QString::fromUtf8("模型") || text == QString::fromUtf8("模型关键点") ||
        text == QString::fromUtf8("关键点")) {
        *mode = ImportRowMode::Model;
        return true;
    }
    if (text == "pick" || text == "nearest" || text == "snap" ||
        text == QString::fromUtf8("拾取") || text == QString::fromUtf8("最近点") ||
        text == QString::fromUtf8("模型拾取")) {
        *mode = ImportRowMode::Pick;
        return true;
    }
    if (text == "external" || text == "fixed" || text == QString::fromUtf8("外部") ||
        text == QString::fromUtf8("模型外") || text == QString::fromUtf8("模型外固定点")) {
        *mode = ImportRowMode::External;
        return true;
    }
    return false;
}

bool findNearestModelVertex(const core::ModelData &model, const std::array<double, 3> &target,
                            vtkIdType *bestId, double *bestDistanceMm) {
    bool found = false;
    double minDistSq = std::numeric_limits<double>::infinity();
    vtkIdType closest = -1;
    for (auto it = model.constBegin(); it != model.constEnd(); ++it) {
        const auto &xyz = it.value();
        if (xyz.size() != 3)
            continue;
        const double dx = xyz[0] - target[0];
        const double dy = xyz[1] - target[1];
        const double dz = xyz[2] - target[2];
        const double distSq = dx * dx + dy * dy + dz * dz;
        if (!found || distSq < minDistSq) {
            found = true;
            minDistSq = distSq;
            closest = vtkIdType(it.key());
        }
    }
    if (!found)
        return false;
    *bestId = closest;
    *bestDistanceMm = std::sqrt(minDistSq);
    return true;
}

} // namespace
bool WorkbenchModel::selectAllKeyPoints() {
    auto model = originalModel();
    if (!model)
        return false;
    QVector<KeyPointDefinition> keys;
    for (auto it = model->constBegin(); it != model->constEnd(); ++it) {
        KeyPointDefinition key;
        key.pointId = it.key();
        keys.append(key);
    }
    return setKeyPoints(keys);
}
bool WorkbenchModel::addKeyPoint(vtkIdType id) {
    auto keys = keyPoints();
    for (const auto &key : keys)
        if (key.pointId == id)
            return true;
    KeyPointDefinition key;
    key.pointId = id;
    keys.append(key);
    return setKeyPoints(keys);
}
bool WorkbenchModel::removeKeyPoint(vtkIdType id) {
    auto keys = keyPoints();
    for (int i = keys.size() - 1; i >= 0; --i)
        if (keys[i].pointId == id)
            keys.removeAt(i);
    return setKeyPoints(keys);
}
bool WorkbenchModel::updateKeyPointsInBox(const std::array<double, 3> &first,
                                          const std::array<double, 3> &second, bool add) {
    const auto model = originalModel();
    if (!model)
        return false;
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(first[axis]) || !std::isfinite(second[axis]))
            return false;
    QSet<vtkIdType> inside;
    for (auto it = model->constBegin(); it != model->constEnd(); ++it) {
        bool contained = true;
        for (int axis = 0; axis < 3; ++axis)
            contained = contained && it.value()[axis] >= std::min(first[axis], second[axis]) &&
                        it.value()[axis] <= std::max(first[axis], second[axis]);
        if (contained)
            inside.insert(it.key());
    }
    QVector<KeyPointDefinition> keys;
    for (const auto &key : keyPoints()) {
        if (add || !inside.contains(key.pointId))
            keys.append(key);
        if (add)
            inside.remove(key.pointId);
    }
    if (add)
        for (auto it = model->constBegin(); it != model->constEnd(); ++it)
            if (inside.contains(it.key())) {
                KeyPointDefinition key;
                key.pointId = it.key();
                keys.append(key);
            }
    return setKeyPoints(keys);
}
bool WorkbenchModel::upsertDisplayedPoint(const DisplayedPointDefinition &point) {
    auto points = displayedPoints();
    for (auto &p : points)
        if (p.pointId == point.pointId) {
            p = point;
            return setDisplayedPoints(points);
        }
    points.append(point);
    return setDisplayedPoints(points);
}

bool WorkbenchModel::importDisplayedPointsFromCsv(const QString &filePath,
                                                  DisplayedPointImportResult *summary,
                                                  QString *error) {
    if (error)
        error->clear();
    if (summary)
        *summary = DisplayedPointImportResult{};

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("无法打开 CSV 文件：%1").arg(file.errorString());
        return false;
    }

    QString content = decodeCsvText(file.readAll());
    content.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    content.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList rawLines = content.split(QLatin1Char('\n'));

    QHash<int, int> columns; // int(CsvColumn) -> column index
    bool headerResolved = false;
    int firstDataLineIndex = 0;

    for (int lineIdx = 0; lineIdx < rawLines.size(); ++lineIdx) {
        const QString trimmed = rawLines[lineIdx].trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;
        QStringList fields;
        QString parseError;
        if (!splitCsvLine(rawLines[lineIdx], fields, &parseError)) {
            if (error)
                *error = tr("第 %1 行 CSV 语法错误：%2").arg(lineIdx + 1).arg(parseError);
            return false;
        }
        bool allEmpty = true;
        for (const auto &f : fields)
            if (!f.trimmed().isEmpty()) {
                allEmpty = false;
                break;
            }
        if (allEmpty)
            continue;

        QHash<int, int> recognized;
        for (int c = 0; c < fields.size(); ++c) {
            CsvColumn col{};
            if (recognizeHeaderColumn(fields[c], &col) && !recognized.contains(int(col)))
                recognized.insert(int(col), c);
        }
        if (!recognized.isEmpty()) {
            columns = recognized;
            firstDataLineIndex = lineIdx + 1;
        } else {
            int effectiveCols = fields.size();
            while (effectiveCols > 0 && fields[effectiveCols - 1].trimmed().isEmpty())
                --effectiveCols;
            if (effectiveCols == 1) {
                columns.insert(int(CsvColumn::Id), 0);
            } else if (effectiveCols == 2) {
                columns.insert(int(CsvColumn::Id), 0);
                columns.insert(int(CsvColumn::Label), 1);
            } else if (effectiveCols == 3) {
                columns.insert(int(CsvColumn::X), 0);
                columns.insert(int(CsvColumn::Y), 1);
                columns.insert(int(CsvColumn::Z), 2);
            } else if (effectiveCols == 4) {
                columns.insert(int(CsvColumn::Id), 0);
                columns.insert(int(CsvColumn::X), 1);
                columns.insert(int(CsvColumn::Y), 2);
                columns.insert(int(CsvColumn::Z), 3);
            } else if (effectiveCols >= 5) {
                columns.insert(int(CsvColumn::Id), 0);
                columns.insert(int(CsvColumn::Label), 1);
                columns.insert(int(CsvColumn::X), 2);
                columns.insert(int(CsvColumn::Y), 3);
                columns.insert(int(CsvColumn::Z), 4);
            }
            firstDataLineIndex = lineIdx;
        }
        headerResolved = true;
        break;
    }

    if (!headerResolved) {
        if (error)
            *error = tr("CSV 文件为空或不包含有效数据");
        return false;
    }

    const bool hasCoordColumns = columns.contains(int(CsvColumn::X)) &&
                                 columns.contains(int(CsvColumn::Y)) &&
                                 columns.contains(int(CsvColumn::Z));
    if (!columns.contains(int(CsvColumn::Id)) && !hasCoordColumns) {
        if (error)
            *error = tr("CSV 表头至少需包含 ID 列或 X/Y/Z 坐标列");
        return false;
    }

    const auto model = originalModel();
    const auto existingKeys = keyPoints();
    QSet<vtkIdType> existingKeyIds;
    for (const auto &k : existingKeys)
        existingKeyIds.insert(k.pointId);

    auto mergedDisplayed = displayedPoints();
    QSet<vtkIdType> usedIds;
    vtkIdType nextAutoExternalId = 5000;
    if (model) {
        for (auto it = model->constBegin(); it != model->constEnd(); ++it) {
            const auto id = vtkIdType(it.key());
            if (id >= nextAutoExternalId)
                nextAutoExternalId = id + 1;
        }
    }
    for (const auto &p : mergedDisplayed) {
        usedIds.insert(p.pointId);
        if (p.pointId >= nextAutoExternalId)
            nextAutoExternalId = p.pointId + 1;
    }

    auto fieldAt = [&columns](const QStringList &fields, CsvColumn col) -> QString {
        const auto it = columns.constFind(int(col));
        if (it == columns.constEnd() || it.value() < 0 || it.value() >= fields.size())
            return {};
        return fields[it.value()].trimmed();
    };

    QVector<DisplayedPointDefinition> imported;
    QVector<vtkIdType> newKeyIds;
    QSet<vtkIdType> pendingKeyIds;
    DisplayedPointImportResult counts;

    for (int lineIdx = firstDataLineIndex; lineIdx < rawLines.size(); ++lineIdx) {
        const int lineNumber = lineIdx + 1;
        const QString trimmed = rawLines[lineIdx].trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;
        QStringList fields;
        QString parseError;
        if (!splitCsvLine(rawLines[lineIdx], fields, &parseError)) {
            if (error)
                *error = tr("第 %1 行 CSV 语法错误：%2").arg(lineNumber).arg(parseError);
            return false;
        }
        bool allEmpty = true;
        for (const auto &f : fields)
            if (!f.trimmed().isEmpty()) {
                allEmpty = false;
                break;
            }
        if (allEmpty)
            continue;

        ImportRowMode mode = ImportRowMode::Auto;
        const QString sourceText = fieldAt(fields, CsvColumn::Source);
        if (!parseRowMode(sourceText, &mode)) {
            if (error)
                *error = tr("第 %1 行来源类型无效：%2（支持 model / pick / external）")
                             .arg(lineNumber)
                             .arg(sourceText);
            return false;
        }

        const QString idText = fieldAt(fields, CsvColumn::Id);
        const QString xText = fieldAt(fields, CsvColumn::X);
        const QString yText = fieldAt(fields, CsvColumn::Y);
        const QString zText = fieldAt(fields, CsvColumn::Z);
        const bool hasCoords = !xText.isEmpty() || !yText.isEmpty() || !zText.isEmpty();

        vtkIdType parsedId = -1;
        const bool hasId = !idText.isEmpty();
        if (hasId && !parsePointIdText(idText, &parsedId)) {
            if (error)
                *error = tr("第 %1 行点 ID 无效：%2").arg(lineNumber).arg(idText);
            return false;
        }

        std::array<double, 3> coords{{0.0, 0.0, 0.0}};
        if (hasCoords) {
            if (!parseFiniteDouble(xText, &coords[0]) || !parseFiniteDouble(yText, &coords[1]) ||
                !parseFiniteDouble(zText, &coords[2])) {
                if (error)
                    *error = tr("第 %1 行 X/Y/Z 坐标必须为三个有限数值（mm）").arg(lineNumber);
                return false;
            }
        }

        double maxDistance = -1.0;
        const QString maxDistText = fieldAt(fields, CsvColumn::MaxDistance);
        if (!maxDistText.isEmpty()) {
            if (!parseFiniteDouble(maxDistText, &maxDistance) || maxDistance < 0.0) {
                if (error)
                    *error = tr("第 %1 行拾取半径/最大距离必须为非负数值").arg(lineNumber);
                return false;
            }
        }

        double cubeSide = 0.0;
        const QString sideText = fieldAt(fields, CsvColumn::CubeSide);
        if (!sideText.isEmpty()) {
            if (!parseFiniteDouble(sideText, &cubeSide) || cubeSide < 0.0) {
                if (error)
                    *error = tr("第 %1 行方块边长必须为非负数值").arg(lineNumber);
                return false;
            }
        }

        quint8 imuAddress = 0;
        const QString imuText = fieldAt(fields, CsvColumn::Imu);
        if (!parseImuAddressText(imuText, &imuAddress)) {
            if (error)
                *error = tr("第 %1 行 IMU 地址无效：%2（支持 0x50~0x57 或留空）")
                             .arg(lineNumber)
                             .arg(imuText);
            return false;
        }

        if (mode == ImportRowMode::Auto) {
            if (!hasCoords) {
                mode = ImportRowMode::Model;
            } else if (hasId && model && model->contains(parsedId)) {
                mode = ImportRowMode::Pick;
            } else {
                mode = ImportRowMode::External;
            }
        }

        DisplayedPointDefinition point;
        point.label = fieldAt(fields, CsvColumn::Label);
        point.cubeSideLengthMm = cubeSide;
        point.imuAddress = imuAddress;

        if (mode == ImportRowMode::Model) {
            if (!model) {
                if (error)
                    *error = tr("第 %1 行导入模型关键点前请先载入模型").arg(lineNumber);
                return false;
            }
            if (!hasId || !model->contains(parsedId)) {
                if (error)
                    *error = tr("第 %1 行模型顶点 ID 不存在：%2").arg(lineNumber).arg(idText);
                return false;
            }
            point.source = DisplayedPointSource::Model;
            point.pointId = parsedId;
            if (!existingKeyIds.contains(parsedId) && !pendingKeyIds.contains(parsedId)) {
                pendingKeyIds.insert(parsedId);
                newKeyIds.append(parsedId);
            }
            ++counts.modelPointCount;
        } else if (mode == ImportRowMode::Pick) {
            if (!model || model->isEmpty()) {
                if (error)
                    *error = tr("第 %1 行按坐标拾取模型点前请先载入模型").arg(lineNumber);
                return false;
            }
            if (!hasCoords) {
                if (error)
                    *error = tr("第 %1 行按坐标拾取缺少 X/Y/Z 坐标").arg(lineNumber);
                return false;
            }
            vtkIdType pickedId = -1;
            double distMm = 0.0;
            if (!findNearestModelVertex(*model, coords, &pickedId, &distMm)) {
                if (error)
                    *error = tr("第 %1 行无法在模型中找到有效顶点").arg(lineNumber);
                return false;
            }
            if (maxDistance >= 0.0 && distMm > maxDistance) {
                if (error)
                    *error = tr("第 %1 行最近模型顶点距离 %2 mm 超过拾取容差 %3 mm")
                                 .arg(lineNumber)
                                 .arg(distMm, 0, 'f', 2)
                                 .arg(maxDistance, 0, 'f', 2);
                return false;
            }
            point.source = DisplayedPointSource::Model;
            point.pointId = pickedId;
            if (!existingKeyIds.contains(pickedId) && !pendingKeyIds.contains(pickedId)) {
                pendingKeyIds.insert(pickedId);
                newKeyIds.append(pickedId);
            }
            ++counts.pickedPointCount;
        } else {
            if (!hasCoords) {
                if (error)
                    *error = tr("第 %1 行模型外固定点缺少 X/Y/Z 坐标").arg(lineNumber);
                return false;
            }
            vtkIdType extId = parsedId;
            if (hasId) {
                if (model && model->contains(extId)) {
                    if (error)
                        *error = tr("第 %1 行外部点 ID %2 与模型顶点 ID 冲突")
                                     .arg(lineNumber)
                                     .arg(qlonglong(extId));
                    return false;
                }
                if (extId >= nextAutoExternalId)
                    nextAutoExternalId = extId + 1;
            } else {
                while ((model && model->contains(nextAutoExternalId)) ||
                       usedIds.contains(nextAutoExternalId))
                    ++nextAutoExternalId;
                extId = nextAutoExternalId++;
            }
            point.source = DisplayedPointSource::External;
            point.pointId = extId;
            point.positionMm = coords;
            usedIds.insert(extId);
            ++counts.externalPointCount;
        }

        imported.append(point);
    }

    if (imported.isEmpty()) {
        if (error)
            *error = tr("CSV 文件中没有可导入的数据行");
        return false;
    }

    if (!newKeyIds.isEmpty()) {
        auto updatedKeys = existingKeys;
        for (const vtkIdType id : newKeyIds) {
            KeyPointDefinition def;
            def.pointId = id;
            updatedKeys.append(def);
        }
        if (!setKeyPoints(updatedKeys)) {
            if (error)
                *error = tr("更新关键点集合失败");
            return false;
        }
    }

    for (const auto &point : imported) {
        auto existing = std::find_if(mergedDisplayed.begin(), mergedDisplayed.end(),
                                     [&point](const DisplayedPointDefinition &item) {
                                         return item.pointId == point.pointId;
                                     });
        if (existing != mergedDisplayed.end())
            *existing = point;
        else
            mergedDisplayed.append(point);
    }

    if (!setDisplayedPoints(mergedDisplayed)) {
        if (error)
            *error = tr("写入持续显示点集合失败");
        return false;
    }

    counts.importedCount = imported.size();
    if (summary)
        *summary = counts;
    return true;
}

bool WorkbenchModel::setDisplayedPointImuAddress(vtkIdType id, quint8 address) {
    auto points = displayedPoints();
    for (auto &point : points) {
        if (point.pointId != id)
            continue;
        if (point.imuAddress == address)
            return true;
        point.imuAddress = address;
        point.orientation = {};
        return setDisplayedPoints(points);
    }
    return false;
}

bool WorkbenchModel::setDisplayedPoints(const QVector<DisplayedPointDefinition> &points) {
    auto configured = points;
    for (auto &point : configured) {
        if (!point.imuAddress)
            continue;
        if (point.imuAddress < core::ImuFirstAddress || point.imuAddress > core::ImuLastAddress)
            return false;
        const auto sample = m_imuMarkerOrientations.constFind(point.imuAddress);
        if (sample != m_imuMarkerOrientations.constEnd())
            point.orientation = sample.value();
    }
    return m_visualization->setDisplayedPoints(configured);
}

void WorkbenchModel::imuMarkerSampleReceived(const core::ImuQuaternionSample &sample) {
    if (!m_imuConnected || sample.address < core::ImuFirstAddress ||
        sample.address > core::ImuLastAddress)
        return;
    KeyPointOrientation orientation;
    orientation.quaternionWxyz = sample.quaternionWxyz;
    if (!orientation.isValid())
        return;
    m_imuMarkerOrientations.insert(sample.address, orientation);
    if (!m_imuMarkerTimer.isActive() && !displayedPoints().isEmpty())
        m_imuMarkerTimer.start();
}

void WorkbenchModel::replayImuSample(const core::ImuQuaternionSample &sample) {
    if (sample.address < core::ImuFirstAddress || sample.address > core::ImuLastAddress)
        return;
    KeyPointOrientation orientation;
    orientation.quaternionWxyz = sample.quaternionWxyz;
    if (!orientation.isValid())
        return;
    m_imuMarkerOrientations.insert(sample.address, orientation);
    if (!m_imuMarkerTimer.isActive() && !displayedPoints().isEmpty())
        m_imuMarkerTimer.start();
}

void WorkbenchModel::refreshImuMarkerOrientations() {
    QHash<vtkIdType, KeyPointOrientation> updates;
    for (const auto &point : displayedPoints()) {
        const auto sample = m_imuMarkerOrientations.constFind(point.imuAddress);
        if (sample != m_imuMarkerOrientations.constEnd() &&
            sample->quaternionWxyz != point.orientation.quaternionWxyz)
            updates.insert(point.pointId, sample.value());
    }
    m_visualization->updateDisplayedPointOrientations(updates);
}

void WorkbenchModel::syncCalculationExternalPoints() {
    core::PointMap external;
    for (const auto &point : m_visualization->displayedPoints()) {
        if (point.source == DisplayedPointSource::External)
            external.insert(point.pointId,
                            {point.positionMm[0], point.positionMm[1], point.positionMm[2]});
    }
    if (external == m_syncedExternalPoints)
        return;
    m_syncedExternalPoints = external;
    m_calculation->setExternalPoints(external);
}

bool WorkbenchModel::removeDisplayedPoints(const QVector<vtkIdType> &ids) {
    QVector<DisplayedPointDefinition> retained;
    for (const auto &point : displayedPoints())
        if (!ids.contains(point.pointId))
            retained.append(point);
    return setDisplayedPoints(retained);
}
bool WorkbenchModel::displayAllKeyPoints() {
    auto points = displayedPoints();
    QSet<vtkIdType> ids;
    for (const auto &point : points)
        ids.insert(point.pointId);
    for (const auto &key : keyPoints())
        if (!ids.contains(key.pointId)) {
            DisplayedPointDefinition point;
            point.pointId = key.pointId;
            point.label = key.label;
            points.append(point);
        }
    return setDisplayedPoints(points);
}
} // namespace application
} // namespace fosd
