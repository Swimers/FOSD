#include "replay/readers/CsvReplayReader.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace fosd {
namespace replay {
namespace {

double parseDouble(const QByteArray &token) {
    const QByteArray trimmed = token.trimmed();
    if (trimmed.isEmpty())
        return std::numeric_limits<double>::quiet_NaN();
    if (trimmed == "NaN")
        return std::numeric_limits<double>::quiet_NaN();
    if (trimmed == "Inf")
        return std::numeric_limits<double>::infinity();
    if (trimmed == "-Inf")
        return -std::numeric_limits<double>::infinity();
    bool ok = false;
    const double val = trimmed.toDouble(&ok);
    return ok ? val : std::numeric_limits<double>::quiet_NaN();
}

QList<QByteArray> splitCsvLine(const QByteArray &raw) {
    QByteArray line = raw;
    while (line.endsWith('\n') || line.endsWith('\r'))
        line.chop(1);
    QList<QByteArray> fields;
    QByteArray current;
    bool inQuotes = false;
    for (int i = 0; i < line.size(); ++i) {
        const char ch = line.at(i);
        if (inQuotes) {
            if (ch == '"') {
                if (i + 1 < line.size() && line.at(i + 1) == '"') {
                    current.append('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                current.append(ch);
            }
        } else if (ch == '"') {
            inQuotes = true;
        } else if (ch == ',') {
            fields.append(current);
            current.clear();
        } else {
            current.append(ch);
        }
    }
    fields.append(current);
    return fields;
}

} // namespace

bool CsvReplayReader::parseMetaAndHeader(QString *error) {
    const QByteArray metaLine = m_file.readLine().trimmed();
    if (!metaLine.startsWith('#')) {
        if (error)
            *error = QStringLiteral("CSV replay requires a '# schema=fosd.interrogator.v2' header");
        return false;
    }
    const auto tokens = metaLine.split(' ');
    for (const auto &tok : tokens) {
        const int eq = tok.indexOf('=');
        if (eq <= 0)
            continue;
        const QString key = QString::fromUtf8(tok.left(eq));
        const QString value = QString::fromUtf8(tok.mid(eq + 1));
        if (key == QStringLiteral("schema"))
            m_meta.schemaId = value;
        else if (key == QStringLiteral("session_id"))
            m_meta.sessionId = value;
        else if (key == QStringLiteral("start_utc"))
            m_meta.startUtc = QDateTime::fromString(value, Qt::ISODateWithMs).toUTC();
        else if (key == QStringLiteral("alg"))
            m_meta.algorithmId = value;
    }
    if (m_meta.schemaId != QStringLiteral("fosd.interrogator.v2")) {
        if (error)
            *error = QStringLiteral("Unsupported CSV schema '%1' (expected fosd.interrogator.v2)")
                         .arg(m_meta.schemaId);
        return false;
    }

    QByteArray headerLine = m_file.readLine();
    while (headerLine.endsWith('\n') || headerLine.endsWith('\r'))
        headerLine.chop(1);
    if (headerLine.isEmpty()) {
        if (error)
            *error = QStringLiteral("CSV replay file is missing column headers");
        return false;
    }
    m_headers = QString::fromUtf8(headerLine).split(',');
    for (int i = 0; i < m_headers.size(); ++i) {
        const QString &name = m_headers[i];
        if (name == QStringLiteral("ts_ms"))
            m_tsCol = i;
        else if (name == QStringLiteral("source"))
            m_sourceCol = i;
        else if (name.startsWith(QStringLiteral("wl_"))) {
            m_wlCols.append(i);
            m_meta.wavelengthLabels.append(name);
        } else if (name.startsWith(QStringLiteral("eps_")))
            m_epsCols.append(i);
        else if (name.startsWith(QStringLiteral("dof_")))
            m_dofCols.append(i);
    }
    if (m_tsCol < 0) {
        if (error)
            *error = QStringLiteral("CSV replay header missing required 'ts_ms' column");
        return false;
    }
    m_meta.kind = ReplaySourceKind::Interrogator;
    m_meta.hasSource = m_sourceCol >= 0;
    m_meta.wavelengthCount = m_wlCols.size();
    m_meta.strainCount = m_epsCols.size();
    m_meta.dofCount = m_dofCols.size();
    m_meta.hasWavelength = !m_wlCols.isEmpty();
    m_meta.hasStrain = !m_epsCols.isEmpty();
    m_meta.hasNodeDof = !m_dofCols.isEmpty();
    return true;
}

bool CsvReplayReader::buildIndex(QString *error) {
    m_rowOffsets.clear();
    m_timestampsMs.clear();
    while (!m_file.atEnd()) {
        const qint64 offset = m_file.pos();
        const QByteArray line = m_file.readLine();
        if (line.trimmed().isEmpty())
            continue;
        // Fast extract ts_ms (usually column 0) without splitting full wide line.
        qint64 ts = 0;
        if (m_tsCol == 0) {
            const int comma = line.indexOf(',');
            const QByteArray token = (comma >= 0 ? line.left(comma) : line).trimmed();
            bool ok = false;
            ts = token.toLongLong(&ok);
            if (!ok) {
                if (error)
                    *error = QStringLiteral("Invalid timestamp at row %1").arg(m_rowOffsets.size());
                return false;
            }
        } else {
            const auto fields = splitCsvLine(line);
            if (m_tsCol >= fields.size()) {
                if (error)
                    *error = QStringLiteral("Malformed CSV row %1").arg(m_rowOffsets.size());
                return false;
            }
            bool ok = false;
            ts = fields[m_tsCol].trimmed().toLongLong(&ok);
            if (!ok) {
                if (error)
                    *error = QStringLiteral("Invalid timestamp at row %1").arg(m_rowOffsets.size());
                return false;
            }
        }
        m_rowOffsets.append(offset);
        m_timestampsMs.append(ts);
    }
    m_meta.frameCount = m_rowOffsets.size();
    if (!m_timestampsMs.isEmpty()) {
        m_meta.startTimestampMs = m_timestampsMs.first();
        m_meta.durationMs = std::max<qint64>(0, m_timestampsMs.last() - m_timestampsMs.first());
    }
    return true;
}

bool CsvReplayReader::open(const QString &path, QString *error) {
    close();
    if (error)
        error->clear();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = m_file.errorString();
        return false;
    }
    m_meta = ReplayMeta();
    m_meta.path = path;
    if (!parseMetaAndHeader(error) || !buildIndex(error)) {
        close();
        return false;
    }
    if (m_rowOffsets.isEmpty()) {
        if (error)
            *error = QStringLiteral("CSV replay file contains no data rows");
        close();
        return false;
    }
    return true;
}

void CsvReplayReader::close() {
    m_file.close();
    m_headers.clear();
    m_tsCol = -1;
    m_sourceCol = -1;
    m_wlCols.clear();
    m_epsCols.clear();
    m_dofCols.clear();
    m_rowOffsets.clear();
    m_timestampsMs.clear();
    m_meta = ReplayMeta();
}

bool CsvReplayReader::parseLine(const QByteArray &line, qint64 index, ReplayFrame *out,
                                QString *error) const {
    const auto fields = splitCsvLine(line);
    if (fields.size() != m_headers.size()) {
        if (error)
            *error = QStringLiteral("CSV row %1 column count mismatch (%2 != %3)")
                         .arg(index)
                         .arg(fields.size())
                         .arg(m_headers.size());
        return false;
    }
    ReplayFrame frame;
    frame.index = index;
    bool ok = false;
    frame.timestampMs = fields[m_tsCol].trimmed().toLongLong(&ok);
    if (!ok) {
        if (error)
            *error = QStringLiteral("Invalid timestamp at row %1").arg(index);
        return false;
    }
    if (m_sourceCol >= 0)
        frame.source = QString::fromUtf8(fields[m_sourceCol]);
    if (!m_wlCols.isEmpty()) {
        frame.wavelengths.reserve(m_wlCols.size());
        for (int col : m_wlCols)
            frame.wavelengths.append(parseDouble(fields[col]));
    }
    if (!m_epsCols.isEmpty()) {
        frame.strains.reserve(m_epsCols.size());
        for (int col : m_epsCols)
            frame.strains.append(parseDouble(fields[col]));
    }
    if (!m_dofCols.isEmpty()) {
        frame.nodeDofs.reserve(m_dofCols.size());
        for (int col : m_dofCols)
            frame.nodeDofs.append(parseDouble(fields[col]));
    }
    frame.valid = true;
    *out = std::move(frame);
    return true;
}

bool CsvReplayReader::readFrameAt(qint64 index, ReplayFrame *out, QString *error) {
    if (error)
        error->clear();
    if (!isOpen() || !out || index < 0 || index >= m_rowOffsets.size()) {
        if (error)
            *error = QStringLiteral("Replay frame index out of range: %1").arg(index);
        return false;
    }
    if (!m_file.seek(m_rowOffsets[int(index)])) {
        if (error)
            *error = m_file.errorString();
        return false;
    }
    return parseLine(m_file.readLine(), index, out, error);
}

qint64 CsvReplayReader::findIndexByTime(qint64 timestampMs) const {
    if (m_timestampsMs.isEmpty())
        return -1;
    const auto it = std::lower_bound(m_timestampsMs.cbegin(), m_timestampsMs.cend(), timestampMs);
    if (it == m_timestampsMs.cend())
        return m_timestampsMs.size() - 1;
    return qint64(it - m_timestampsMs.cbegin());
}

} // namespace replay
} // namespace fosd
