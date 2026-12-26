#include "storage/writers/CsvWriter.h"

namespace fosd {
namespace storage {
namespace {

QString escapeCsvField(const QString &text) {
    if (text.contains(',') || text.contains('"') || text.contains('\r') || text.contains('\n')) {
        QString escaped = text;
        escaped.replace('"', QStringLiteral("\"\""));
        return '"' + escaped + '"';
    }
    return text;
}

QString formatCsvValue(const QVariant &value, const StorageColumn &column) {
    if (!value.isValid() || value.isNull())
        return QString();
    if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Float)
        return escapeCsvField(formatReal(value.toDouble(), column.format, column.precision));
    return escapeCsvField(value.toString());
}

QString sanitizeMetaValue(QString value) {
    value.replace('\r', ' ');
    value.replace('\n', ' ');
    value.replace(' ', '_');
    return value;
}

bool metaMatchesSchemaId(const QByteArray &commentLine, const QString &schemaId) {
    if (schemaId.isEmpty())
        return true;
    const QByteArray expected = QStringLiteral("schema=%1").arg(schemaId).toUtf8();
    const QList<QByteArray> tokens = commentLine.trimmed().split(' ');
    return tokens.contains(expected);
}

} // namespace

QByteArray CsvWriter::buildMetaLine() const {
    if (m_schema.schemaId.isEmpty() && m_schema.meta.isEmpty())
        return QByteArray();
    QStringList parts;
    parts.append(QStringLiteral("#"));
    if (!m_schema.schemaId.isEmpty())
        parts.append(QStringLiteral("schema=%1").arg(sanitizeMetaValue(m_schema.schemaId)));
    for (const auto &entry : m_schema.meta) {
        if (entry.first == QStringLiteral("schema"))
            continue;
        parts.append(QStringLiteral("%1=%2").arg(sanitizeMetaValue(entry.first),
                                                 sanitizeMetaValue(entry.second)));
    }
    return parts.join(' ').toUtf8() + '\n';
}

bool CsvWriter::open(const QString &path, const StorageTableSchema &schema, QString *error) {
    close();
    if (error)
        error->clear();
    if (schema.columns.isEmpty()) {
        if (error)
            *error = QStringLiteral("CSV schema has no columns");
        return false;
    }
    if (!prepareOutputPath(path, error))
        return false;
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadWrite)) {
        if (error)
            *error = m_file.errorString();
        return false;
    }
    m_schema = schema;
    const QByteArray metaLine = buildMetaLine();
    const QByteArray header = schemaColumnNames(m_schema).join(',').toUtf8() + '\n';

    if (m_file.size() == 0) {
        const QByteArray preamble = metaLine + header;
        if (m_file.write(preamble) != preamble.size() || !m_file.flush()) {
            if (error)
                *error = m_file.errorString();
            m_file.resize(0);
            close();
            return false;
        }
    } else {
        QByteArray firstLine = m_file.readLine();
        QByteArray existingHeader;
        if (firstLine.startsWith('#')) {
            if (!metaMatchesSchemaId(firstLine, m_schema.schemaId)) {
                if (error)
                    *error = QStringLiteral(
                                 "Existing CSV schema does not match '%1'; choose a new file")
                                 .arg(m_schema.schemaId);
                close();
                return false;
            }
            existingHeader = m_file.readLine();
        } else {
            // Files without a # schema=... comment (including legacy 33-col files) are rejected
            // when the header does not match the current schema.
            existingHeader = firstLine;
        }
        if (existingHeader != header) {
            if (error)
                *error = QStringLiteral(
                    "Existing CSV header does not match the current storage schema; choose a new file");
            close();
            return false;
        }
    }

    if (m_file.size() > 0) {
        if (!m_file.seek(m_file.size() - 1) || m_file.read(1) != "\n") {
            if (error)
                *error = QStringLiteral("Existing CSV ends with an incomplete record");
            close();
            return false;
        }
        if (!m_file.seek(m_file.size())) {
            if (error)
                *error = m_file.errorString();
            close();
            return false;
        }
    }
    return true;
}

bool CsvWriter::write(const QVector<StorageRecord> &records, QString *error) {
    if (records.isEmpty())
        return true;
    const int columnCount = m_schema.columns.size();
    if (!validateRecords(records, columnCount, error))
        return false;
    if (!isOpen()) {
        if (error)
            *error = QStringLiteral("CSV writer is not open");
        return false;
    }

    QByteArray bytes;
    bytes.reserve(records.size() * columnCount * 12);
    QStringList fields;
    fields.reserve(columnCount);
    for (const auto &record : records) {
        fields.clear();
        for (int i = 0; i < columnCount; ++i)
            fields.append(formatCsvValue(record.values[i], m_schema.columns[i]));
        bytes += fields.join(',').toUtf8();
        bytes += '\n';
    }

    const qint64 originalSize = m_file.size();
    if (m_file.write(bytes) == bytes.size() && m_file.flush())
        return true;
    if (error)
        *error = m_file.errorString();
    if (!m_file.resize(originalSize) || !m_file.seek(originalSize)) {
        if (error)
            *error += QStringLiteral("; unable to roll back the CSV append");
    }
    return false;
}

bool CsvWriter::flush(QString *error) {
    if (error)
        error->clear();
    if (isOpen() && m_file.flush())
        return true;
    if (error)
        *error = isOpen() ? m_file.errorString() : QStringLiteral("CSV writer is not open");
    return false;
}

void CsvWriter::close() {
    m_file.close();
    m_schema = StorageTableSchema();
}

} // namespace storage
} // namespace fosd
