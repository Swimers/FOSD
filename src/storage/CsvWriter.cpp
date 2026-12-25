#include "CsvWriter.h"
#include <QSaveFile>
#include <limits>

namespace fosd {
namespace storage {
namespace {
QString csvField(const QVariant &value) {
    QString text;
    if (value.isValid() && !value.isNull()) {
        if (value.typeId() == QMetaType::Double)
            text =
                QString::number(value.toDouble(), 'g', std::numeric_limits<double>::max_digits10);
        else
            text = value.toString();
    }
    if (text.contains(',') || text.contains('"') || text.contains('\r') || text.contains('\n')) {
        text.replace("\"", "\"\"");
        text = '"' + text + '"';
    }
    return text;
}
} // namespace

bool CsvWriter::upgradeLegacySchema(const QByteArray &header, QString *error) {
    QSaveFile upgraded(m_file.fileName());
    if (!upgraded.open(QIODevice::WriteOnly) || upgraded.write(header) != header.size()) {
        if (error)
            *error = upgraded.errorString();
        return false;
    }

    const QByteArray extraColumns(ColumnCount - LegacyStorageColumnCount, ',');
    bool quoted = false;
    int fields = 1;
    while (!m_file.atEnd()) {
        QByteArray line = m_file.readLine();
        for (char byte : line) {
            if (byte == '"')
                quoted = !quoted;
            else if (byte == ',' && !quoted)
                ++fields;
        }
        if (!line.endsWith('\n') || (!quoted && fields != LegacyStorageColumnCount)) {
            if (error)
                *error = QStringLiteral("Existing CSV has an incomplete or invalid legacy record");
            return false;
        }
        if (!quoted) {
            line.chop(1);
            line += extraColumns + '\n';
            fields = 1;
        }
        if (upgraded.write(line) != line.size()) {
            if (error)
                *error = upgraded.errorString();
            return false;
        }
    }
    if (quoted || m_file.error() != QFile::NoError) {
        if (error)
            *error = quoted ? QStringLiteral("Existing CSV ends in a quoted field")
                            : m_file.errorString();
        return false;
    }

    // Close the source handle before replacing it, including on Windows.
    m_file.close();
    if (!upgraded.commit()) {
        if (error)
            *error = upgraded.errorString();
        return false;
    }
    if (!m_file.open(QIODevice::ReadWrite)) {
        if (error)
            *error = m_file.errorString();
        return false;
    }
    return true;
}

bool CsvWriter::open(const QString &path, QString *error) {
    close();
    if (error)
        error->clear();
    if (!prepareOutputPath(path, error))
        return false;
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadWrite)) {
        if (error)
            *error = m_file.errorString();
        return false;
    }
    const auto columns = storageColumnNames();
    const QByteArray header = columns.join(',').toUtf8() + '\n';
    if (m_file.size() == 0) {
        if (m_file.write(header) != header.size() || !m_file.flush()) {
            if (error)
                *error = m_file.errorString();
            m_file.resize(0);
            close();
            return false;
        }
    } else {
        const QByteArray existingHeader = m_file.readLine();
        const QByteArray legacyHeader = columns.mid(0, LegacyStorageColumnCount).join(',').toUtf8() + '\n';
        if (existingHeader == legacyHeader) {
            if (!upgradeLegacySchema(header, error)) {
                close();
                return false;
            }
        } else if (existingHeader != header) {
            if (error)
                *error = QStringLiteral("Existing CSV header does not match the storage schema");
            close();
            return false;
        }
    }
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
    return true;
}

bool CsvWriter::write(const QVector<StorageRecord> &records, QString *error) {
    if (!validateRecords(records, error))
        return false;
    if (!isOpen()) {
        if (error)
            *error = QStringLiteral("CSV writer is not open");
        return false;
    }
    QByteArray bytes;
    for (const auto &record : records) {
        QStringList fields;
        for (const auto &value : record.values)
            fields.append(csvField(value));
        bytes += fields.join(',').toUtf8() + '\n';
    }
    const qint64 originalSize = m_file.size();
    if (m_file.write(bytes) == bytes.size() && m_file.flush())
        return true;
    if (error)
        *error = m_file.errorString();
    // Undo this batch's append on a normal seekable local file.
    if (!m_file.resize(originalSize) || !m_file.seek(originalSize))
        if (error)
            *error += QStringLiteral("; unable to roll back the CSV append");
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
}
} // namespace storage
} // namespace fosd
