#pragma once

#include "replay/interfaces/IReplayReader.h"
#include <QFile>
#include <QMap>
#include <QVector>

namespace fosd {
namespace replay {

// Reads fosd.interrogator.v2 CSV files using a compact qint64 byte-offset index
// built once on open() so random seek is O(1).
class CsvReplayReader final : public IReplayReader {
public:
    ~CsvReplayReader() override {
        close();
    }

    bool open(const QString &path, QString *error) override;
    void close() override;
    bool isOpen() const override {
        return m_file.isOpen();
    }
    const ReplayMeta &meta() const override {
        return m_meta;
    }
    qint64 frameCount() const override {
        return m_rowOffsets.size();
    }
    bool readFrameAt(qint64 index, ReplayFrame *out, QString *error) override;
    qint64 findIndexByTime(qint64 timestampMs) const override;

private:
    bool parseMetaAndHeader(QString *error);
    bool buildIndex(QString *error);
    bool parseLine(const QByteArray &line, qint64 index, ReplayFrame *out, QString *error) const;

    QFile m_file;
    ReplayMeta m_meta;
    QStringList m_headers;
    int m_tsCol = -1;
    int m_sourceCol = -1;
    QVector<int> m_wlCols;
    QVector<int> m_epsCols;
    QVector<int> m_dofCols;
    QVector<qint64> m_rowOffsets;
    QVector<qint64> m_timestampsMs;
};

} // namespace replay
} // namespace fosd
