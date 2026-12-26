#pragma once

#include "storage/interfaces/IStorageWriter.h"
#include <QFile>

namespace fosd {
namespace storage {

class CsvWriter final : public IStorageWriter {
public:
    ~CsvWriter() override {
        close();
    }
    StorageFormat format() const override {
        return StorageFormat::Csv;
    }
    bool open(const QString &path, const StorageTableSchema &schema, QString *error) override;
    bool write(const QVector<StorageRecord> &records, QString *error) override;
    bool flush(QString *error) override;
    void close() override;
    bool isOpen() const override {
        return m_file.isOpen();
    }
    QString path() const override {
        return m_file.fileName();
    }

private:
    QByteArray buildMetaLine() const;
    QFile m_file;
    StorageTableSchema m_schema;
};

} // namespace storage
} // namespace fosd
