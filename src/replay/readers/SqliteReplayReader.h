#pragma once

#include "replay/interfaces/IReplayReader.h"
#include <QSqlDatabase>

namespace fosd {
namespace replay {

// Reads fosd.interrogator.v2 SQLite databases in read-only mode with a 256-row
// paging cache and O(log N) binary/index seek.
class SqliteReplayReader final : public IReplayReader {
public:
    static constexpr qint64 PageSize = 256;

    ~SqliteReplayReader() override {
        close();
    }

    bool open(const QString &path, QString *error) override;
    void close() override;
    bool isOpen() const override {
        return m_db.isOpen();
    }
    const ReplayMeta &meta() const override {
        return m_meta;
    }
    qint64 frameCount() const override {
        return m_meta.frameCount;
    }
    bool readFrameAt(qint64 index, ReplayFrame *out, QString *error) override;
    qint64 findIndexByTime(qint64 timestampMs) const override;

private:
    bool loadPage(qint64 startIndex, QString *error);

    QSqlDatabase m_db;
    QString m_connectionName;
    ReplayMeta m_meta;
    QStringList m_selectColumns;
    int m_tsCol = -1;
    int m_sourceCol = -1;
    QVector<int> m_wlCols;
    QVector<int> m_epsCols;
    QVector<int> m_dofCols;
    qint64 m_firstTsMs = 0;
    qint64 m_pageStart = -1;
    QVector<ReplayFrame> m_page;
};

} // namespace replay
} // namespace fosd
